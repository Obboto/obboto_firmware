// human-machine interaction
#include "mod_button.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/timers.h"
#include "system_manage.h"
#include "driver/gpio.h"
#include "app_ui.h"
#include "app_ota.h"
#include "olog.h"
#include "freertos/queue.h"
#include "app_timer.h"
#include "cJSON.h"
#include <time.h>
#include "esp_random.h"
#include "esp_log.h"
#include "app_ui_music.h"
#include "app_scene.h"
#include "app_hmi.h"
// #include "app_clock.h"
#include "app_show_time.h"
#include "qma6100p.h"
#include "app_behavior.h"
#include "esp_timer.h"

#include "pir_interface.h"


static void app_hmi_handle_single_tap(void);
static void app_hmi_handle_double_tap(void);
static void app_hmi_handle_triple_tap(void);
static void app_hmi_check_tap_timeout(void);
static void app_hmi_tap_handler(uint8_t int_src0, uint8_t int_src1);

// Tap state is defined here only
static uint8_t tap_pending = 0;       // 0: idle. 1: waiting to identify a single or double tap.
static uint32_t tap_start_time = 0;   // Record the time of the first tap
#define TAP_WAIT_TIMEOUT_MS 2000       // Double-tap timeout

static button_obj_t reset_button_obj;
static esp_timer_handle_t long_press_timer = NULL;
static button_obj_t pir_obj[PIR_SENSOR_AMOUNT];
static TimerHandle_t _timer_handle;
static TaskHandle_t _task_handle = NULL;
static QueueHandle_t _gensor_evt_queue = NULL;
static QueueHandle_t timer_cmd_queue = NULL;
static bool sensors_initialized = false;
static bool pir_enabled = true;  // Enable PIR by default

#define BOOT_GIF_PATH   "/sdcard/cartoon/people"
#define MQTT_TIMEOUNT_GIF "/sdcard/cartoon/people/304.gif"

// PIR trigger state structure
typedef struct {
    bool pir_triggered[PIR_SENSOR_AMOUNT];  // Track the trigger state of each PIR sensor
    bool is_collecting;                     // Collection state flag
    bool is_in_delay;                       // Random-delay state flag
    bool pir_processed[PIR_SENSOR_AMOUNT];  // Track whether the PIR trigger has already been handled to prevent duplicate actions
} pir_collect_state_t;

// Global variables
static pir_interaction_level_t pir_interaction_level = PIR_LEVEL_MEDIUM;  // Default to medium sensitivity
static pir_collect_state_t pir_collect_state = {0};
static uint8_t pir_trigger_count_30min = 0;   // Number of triggers within 30 minutes
static QueueHandle_t interactive_queue = NULL;
static bool interactive_state = true;  // PIR interaction state

// PIR result message structure
typedef struct __attribute__((packed)) {
    uint8_t triggered_count;
    uint8_t triggered_pirs[PIR_SENSOR_AMOUNT];
    bool is_real_trigger;
    bool is_valid_audio;        // Keep only the audio validity flag
} pir_result_msg_t;

// Declare the message queue handle
static QueueHandle_t pir_result_queue = NULL;

static const char *TAG = "APP_HMI";

// PIR counter structure
typedef struct {
    uint8_t pir1;
    uint8_t pir2;
    uint8_t pir3;
} pir_counts_t;

static pir_counts_t pir_all_counts = {0};

// Animation path message queue
static QueueHandle_t s_gif_queue = NULL;
#define GIF_PATH_MAX_LEN 128
#define GIF_QUEUE_SIZE 5


static int16_t audio_samples[10] = {0};   // Store 10 samples
static int audio_sample_count = 0;        // Current sample count
static int16_t audio_max_volume = 0;      // Peak volume
static bool audio_sampling_active = false; // Sampling state flag


static int16_t get_current_audio_volume(void);
static void app_hmi_check_tap_timeout(void);

// Get a random animation path and play the animation
// force: true always plays an animation, false plays one with a 50 percent chance
static void play_random_gif(uint8_t pir_count) {
    if (pir_count >= 3) {
        if (is_system_online())
        {
            if (esp_random() % 2 == 0)
            {   
                OLOG_INFO("随机选择自主行为");
                behavior_type_t behavior_type = app_behavior_get_current_type();
                app_behavior_action(behavior_type);
            }else{
                OLOG_INFO("随机选择请求服务器");
                send_pir_mqtt_message(pir_trigger_count_30min,pir_collect_state.pir_triggered[0], pir_collect_state.pir_triggered[1],0);
            }
        }else{
            if (esp_random() % 2 == 0)
            {
                behavior_type_t behavior_type = app_behavior_get_current_type();
                app_behavior_action(behavior_type);
            }else{
                char *gif_path = app_file_management_get_random_file(BOOT_GIF_PATH);
                if (!is_in_scene()) {
                    // app_show_time_pause();
                    ui_save_current_gif();
                    ui_show_gif(gif_path, false, ui_restore_saved_gif);
                }
            }
        }
    }   
}

static uint8_t _read_reset_button(void *arg) {
    static uint8_t shown = 0;
    static uint8_t release_count = 0;

    if (gpio_get_level(RESET_BUTTON_PIN) == 0) {
        // When pressed
        if (!shown && long_press_timer == NULL) {
            ui_clear_string();
            ui_show_string(0, 0, "Reset", COLOR_RED, FONT_1206);
            ui_enable_string();
            ui_flush();
            shown = 1;
        }
        release_count = 0; // Reset the release counter
        return 1;
    } else {
        // When released
        if (shown && ++release_count > 10) {
            ui_clear();
            shown = 0;
            release_count = 0;
        }
        return 0;
    }
}

static uint8_t _read_pir_state(void *arg) {
    return pir_read_state((int)arg);
}

void pir_adj_sensitive(int sensitive_level,int pir_num) {
    if (sensitive_level < 1 || sensitive_level > 10) {
        OLOG_ERROR("illegal sensitive level");
        return;
    }
    pir_sensitive_adjustment(sensitive_level , pir_num);
}

static void _hmi_task(void *args) {
    pir_result_msg_t msg;
    timer_cmd_t timer_cmd;
    char gif_path[GIF_PATH_MAX_LEN];
    interactive_msg_t interactive_msg;
    
    while(1) {
         button_tick(BTN_TICK_INTERVAL);

         if (!sensors_initialized)
         {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
         }
         
        // Handle interaction control messages
        if (xQueueReceive(interactive_queue, &interactive_msg, 0) == pdTRUE) {
            interactive_state = (interactive_msg.cmd == INTERACTIVE_CMD_ENABLE);
            OLOG_INFO("交互状态更新为: %d", interactive_state);
            
            // Clear all state when interaction is disabled
            if (!interactive_state) {
                if (app_timer_is_active(TIMER_COLLECT)) {
                    app_timer_stop(TIMER_COLLECT);
                }
                if (app_timer_is_active(TIMER_RANDOM_DELAY)) {
                    app_timer_stop(TIMER_RANDOM_DELAY);
                }
                if (app_timer_is_active(TIMER_PIR_COLLECT)) {
                    app_timer_stop(TIMER_PIR_COLLECT);
                    OLOG_INFO("30分钟计时器结束清空PIR所有状态\n");
                }
                pir_trigger_count_30min = 0;
                memset(&pir_collect_state, 0, sizeof(pir_collect_state));
            }
        }
        // Handle audio sampling
        if (audio_sampling_active && audio_sample_count < 10) {
            // Read the current volume
            int16_t current_volume = get_current_audio_volume();
            
            // Store the sample
            audio_samples[audio_sample_count] = current_volume;
            
            // Update the maximum
            if (current_volume > audio_max_volume) {
                audio_max_volume = current_volume;
            }
            
            audio_sample_count++;
            vTaskDelay(pdMS_TO_TICKS(50));
        }
        // Process PIR queue messages only outside a scene. The resulting animations need no additional scene check.
        if (xQueueReceive(pir_result_queue, &msg, 0) == pdTRUE && !is_in_scene()) {
            char pir_info[64] = {0};
            int pos = 0;
            for (int i = 0; i < PIR_SENSOR_AMOUNT; i++) {
                if (msg.triggered_pirs[i]) {
                    pos += snprintf(pir_info + pos, sizeof(pir_info) - pos, "%d ", i);
                }
            }
            ui_save_current_gif();
            // Start the random-delay timer
            uint8_t current_pir_count = 0;
                for (int i = 0; i < PIR_SENSOR_AMOUNT; i++) {
                    if (msg.triggered_pirs[i]) {
                        current_pir_count++;
                        }
                    }
                // Select an action based on the number of triggers within 30 minutes
                if (pir_trigger_count_30min == 1) { 
                    app_timer_start_random_delay_with_range(pir_interaction_level, pir_trigger_count_30min); 
                    if (current_pir_count >= 1 && current_pir_count <= 2) {
                        if (is_system_online()) {
                            send_pir_mqtt_message(pir_trigger_count_30min,pir_collect_state.pir_triggered[0], pir_collect_state.pir_triggered[1],0);
                        }else{
                            play_random_gif(pir_trigger_count_30min);
                        }
                        
                    } 
                    else if (current_pir_count == 3) {
                        OLOG_INFO("过去30分钟内没有触发，当前3个PIR同时触发\n");
                        if (is_system_online()) {
                            send_pir_mqtt_message(pir_trigger_count_30min,pir_collect_state.pir_triggered[0], pir_collect_state.pir_triggered[1],0);
                        } else {
                             play_random_gif(pir_trigger_count_30min);
                        }
                    }
                }
                else if (pir_trigger_count_30min == 2) {
                    app_timer_start_random_delay_with_range(pir_interaction_level, pir_trigger_count_30min); 
                    if(msg.is_valid_audio) {
                        if (is_system_online()) {
                            send_pir_mqtt_message(pir_trigger_count_30min,pir_collect_state.pir_triggered[0], pir_collect_state.pir_triggered[1],0);
                        } else {
                            OLOG_INFO("在有人来了表情集中任选一个播放\n");
                             play_random_gif(pir_trigger_count_30min);
                        }
                    }else{
                        OLOG_INFO("声音无明显变化\n");
                        play_random_gif(pir_trigger_count_30min);
                    }
                }
                else if (pir_trigger_count_30min == 3 || pir_trigger_count_30min == 4) {
                    app_timer_start_random_delay_with_range(pir_interaction_level, pir_trigger_count_30min); 
                    if(msg.is_valid_audio) {
                        if (is_system_online()) {
                            send_pir_mqtt_message(pir_trigger_count_30min,pir_collect_state.pir_triggered[0], pir_collect_state.pir_triggered[1],0);
                        } else {
                            //Animations for someone approaching
                            play_random_gif(pir_trigger_count_30min);
                        }
                    }else{
                        //Animations for looking around
                        play_random_gif(pir_trigger_count_30min);
                    }
                }
                else {
                    app_timer_start_random_delay_with_range(pir_interaction_level, pir_trigger_count_30min); 
                    if(msg.is_valid_audio) {
                        play_random_gif(pir_trigger_count_30min);
                    }
                }
        }
        
        // Handle accelerometer events
        uint32_t gsensor_int = 0;
        if (xQueueReceive(_gensor_evt_queue, &gsensor_int, pdMS_TO_TICKS(BTN_TICK_INTERVAL)) == pdTRUE) {
            if (gsensor_int == GSENSOR_INT1_PIN_118 || gsensor_int == GSENSOR_INT1_PIN_OLD) {
                uint8_t status0 = 0, status1 = 0;
                qma6100p_register_read(0x0A, &status0, 1);
                qma6100p_register_read(0x0B, &status1, 1);
                
                // Process valid interrupts only. Detailed logging has been removed.
                if (status0 != 0 || status1 != 0) {
                    app_hmi_tap_handler(status0, status1);
                }
            }
        }
        // Check whether the tap state timed out
        app_hmi_check_tap_timeout();
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

static void pir_callback(uint8_t event, void *arg) {
    int idx = (int)arg;
    if (idx >= PIR_SENSOR_AMOUNT) {
        return;
    }

    if (!interactive_state) {
        return;
    }
    
    if(is_blufi_connected()) {
        extern int pir_num;
        extern QueueHandle_t _fpc_queue;
        if (pir_num == idx) {
            pir_num = -1;
            char buffer[64] = {0};
            snprintf(buffer, sizeof(buffer), "PIR[%d] 触发", idx);
            esp_blufi_send_custom_data((uint8_t *)buffer, strlen(buffer));  
            uint8_t color[3] = {255, 255, 255};
            xQueueSend(_fpc_queue, &color, 0);
        }

        return;
    }

    if (event == BTN_UNPRESS) {
        pir_collect_state.pir_processed[idx] = false;
        OLOG_INFO("PIR[%d] 释放，准备下次触发\n", idx);
        return;
    }

    if (pir_is_trigger((int)event) == false) {
        return;
    }
    
    if (pir_collect_state.is_in_delay) {
        return;
    }
    
    if (pir_collect_state.pir_processed[idx]) {
        return;
    }
    
    // Initialize on the first PIR trigger
    if (!pir_collect_state.is_collecting) {
        // Reset audio sampling variables
        memset(audio_samples, 0, sizeof(audio_samples));
        audio_sample_count = 0;
        audio_max_volume = 0;
        audio_sampling_active = true;
        
        if (!app_timer_is_active(TIMER_PIR_COLLECT)) {
            app_timer_start(TIMER_PIR_COLLECT);
            OLOG_INFO("启动30分钟计时器\n");
        }
        
        memset(&pir_collect_state, 0, sizeof(pir_collect_state));
        pir_collect_state.is_collecting = true;
        
        // Start the one-second sampling timer
        app_timer_start(TIMER_COLLECT);
    }
    
    pir_collect_state.pir_triggered[idx] = true;
    pir_collect_state.pir_processed[idx] = true;
}


// Thirty-minute timer callback
static void thirty_min_timer_callback(TimerHandle_t timer) {
    OLOG_INFO(" === 30分钟周期结束触发总次数: %d === ", pir_trigger_count_30min);

    
    // Stop the one-second sampling timer
    app_timer_stop(TIMER_COLLECT);
    app_timer_stop(TIMER_RANDOM_DELAY);
    
    // Ensure the thirty-minute timer state is updated
    update_timer_status(TIMER_PIR_COLLECT, TIMER_STATE_STOPPED);
    
    // Reset all state
    pir_trigger_count_30min = 0;
    memset(&pir_collect_state, 0, sizeof(pir_collect_state));
}

// Random-delay timer callback
static void random_delay_timer_callback(TimerHandle_t timer) {
    OLOG_INFO("=== 随机延时结束 ===\n");
     app_hmi_set_delay_state(false);  // Clear the delay state first
    // Reset each PIR sensor's handled flag so it can trigger again
    for (int i = 0; i < PIR_SENSOR_AMOUNT; i++) {
        pir_collect_state.pir_processed[i] = false;
    }
    update_timer_status(TIMER_RANDOM_DELAY, TIMER_STATE_STOPPED);
    start_audio_sampling(false);
    reset_audio_sampling();
}

// Read the current audio volume
static int16_t get_current_audio_volume(void) {
    uint8_t sample_buffer[256];
    size_t bytes_read = i2s_rx_read(sample_buffer, sizeof(sample_buffer));
    
    int16_t max_vol = 0;
    for (int i = 0; i < bytes_read / 2; i++) {
        int16_t volume = abs(((int16_t*)sample_buffer)[i]);
        if (volume > max_vol) {
            max_vol = volume;
        }
    }
    
    return max_vol;
}

// One-second sampling timer callback
static void collect_timer_callback(TimerHandle_t timer) {
    if (app_timer_is_active(TIMER_PIR_COLLECT)) {
        OLOG_INFO("=== 收集周期数据如下 ===\n");
        
        // Stop sampling
        audio_sampling_active = false;
        
        pir_result_msg_t msg;
        memset(&msg, 0, sizeof(msg));
        
        // Use the peak sample volume to determine validity
        msg.is_valid_audio = (audio_max_volume > 200);
        
        // Count the triggered PIR sensors and combine the log entries
        msg.triggered_count = 0;
        char pir_info[64] = {0};
        int pos = 0;
        
        for (int i = 0; i < PIR_SENSOR_AMOUNT; i++) {
            if (pir_collect_state.pir_triggered[i]) {
                msg.triggered_count++;
                msg.triggered_pirs[i] = 1;
                pos += snprintf(pir_info + pos, sizeof(pir_info) - pos, "%d ", i);
            }
        }
        
        OLOG_INFO("触发的PIR序号: %s, 触发总数: %d, 音频最大值: %d, 采样次数: %d", 
                  pir_info, msg.triggered_count, audio_max_volume, audio_sample_count);
        
        // Reset the sampling state
        pir_collect_state.is_collecting = false;
        xQueueSend(pir_result_queue, &msg, 0);
        
        if (msg.triggered_count > 0) {
            pir_trigger_count_30min++;
        }
    }
}

// Handler for the MQTT instruct command
// static void mqtt_instruct_callback(void) {
//     // Stop the response timer when the MQTT instruct command arrives
//     app_timer_stop(TIMER_MQTT_RESPONSE);
// }

// MQTT response timeout callback
static void mqtt_response_timer_callback(TimerHandle_t timer) {
    OLOG_ERROR("MQTT响应超时，随机播放动画\n");
    if (!is_in_scene()) {
        // Save the current animation, if any, so it can resume afterward
        bool need_resume = is_showing_gif() && is_net_connected();
        if ( need_resume ) {
            ui_save_current_gif();
        }
        ui_show_gif(MQTT_TIMEOUNT_GIF, false, need_resume ? (ui_callback)ui_restore_saved_gif : NULL); 
    }
}

void reset_handler(void) {
    // set reset flag
    uint32_t value = 1;
    set_user_data_by_key("factory_reset", &value, sizeof(value));
    
    // cleat wifi config
    esp_wifi_restore();

    // clear screen
    ui_disable_gif();
    vTaskDelay(pdMS_TO_TICKS(50));
    ui_clear_string();
    ui_show_string(21, 0, "FACTORY RESET", COLOR_YELLOW, FONT_1206);
    ui_enable_string();
    ui_flush();
    vTaskDelay(pdMS_TO_TICKS(2000));
    ui_clear();
    OLOG_INFO("goodbye");
    vTaskDelay(pdMS_TO_TICKS(100));

    // restart
    esp_restart();
    abort();
}

static void long_press_timer_cb(void){
    static uint8_t cnt = 0;
    if (cnt > 10)
    {
        ui_clear();
        vTaskDelay(pdMS_TO_TICKS(50));
        ui_clear_string();
        ui_show_string(0, 0, "Restore", COLOR_RED, FONT_1206);
        ui_enable_string();
        ui_flush();
        vTaskDelay(pdMS_TO_TICKS(10*1000));
        OLOG_INFO("long long pressed");
        cnt = 0;
        boot_form_factory();
        esp_restart();
    }
    
    if(_read_reset_button(NULL) == 1){
        cnt++;
    }else{
        cnt = 0;
        OLOG_INFO("long pressed");
        reset_handler();
    }
}

static void reset_button_callback(uint8_t event, void *arg) {
    OLOG_INFO("reset_button_callback, event %d", event);
    if (event == BTN_EVENT_SIGNLE_CLICK)
    {
        if(is_blufi_connected()) {
            char buffer[64] = {0};
            sniprintf(buffer, sizeof(buffer), "按键按下");
            esp_blufi_send_custom_data((uint8_t *)buffer, strlen(buffer));
        }
    } else if (event == BTN_EVENT_DOUBLE_CLICK) {
        static bool flag = false;
        if (flag) {
            char fw_url[256];
            if (is_has_new_firmware(fw_url)) {
                app_ota_start(fw_url);
            }
        }
        flag = true;
    } else if (event == BTN_EVENT_LONG_HOLD) {
        //create a 1S timer
        if (long_press_timer == NULL) {
            es8388_spkvol_set(25); 
            app_music_play("/sdcard/music/hint/ResetPressed.mp3", false, NULL);
            esp_timer_create_args_t timer_config = {
                .arg = NULL,
                .name = "long_press_timer",
                .dispatch_method = ESP_TIMER_TASK,
                .callback = long_press_timer_cb
            };

            if(esp_timer_create(&timer_config, &long_press_timer) == ESP_OK && 
                esp_timer_start_periodic(long_press_timer, 1 * 1000 * 1000) == ESP_OK){
                OLOG_INFO("long_press_timer start");
            }
        }
    } 
}

// Interrupt handler
static IRAM_ATTR void _isr_handler(void* arg) {
    static uint32_t isr_count = 0;
    isr_count++;
    
    if (_gensor_evt_queue != NULL) {
        uint32_t gpio_num = (uint32_t)arg;
        BaseType_t xHigherPriorityTaskWoken = pdFALSE;
        xQueueSendFromISR(_gensor_evt_queue, &gpio_num, &xHigherPriorityTaskWoken);
        
        if (xHigherPriorityTaskWoken) {
            portYIELD_FROM_ISR();
        }
    }
}

// Read and handle the interrupt status
qma6100p_tap_type_t qma6100p_get_tap_type(void)
{
    uint8_t status0 = 0, status1 = 0;
    
    // Read both interrupt status registers
    ESP_ERROR_CHECK(qma6100p_register_read(0x0A, &status0, 1));
    ESP_ERROR_CHECK(qma6100p_register_read(0x0B, &status1, 1));
    
    OLOG_INFO("中断状态: 0x%02X 0x%02X", status0, status1);
    
    // Interrupts are latched and cleared on read
    
    // Check tap types in priority order
    if (status0 & 0x80) {  // Single tap (0x0A<7>)
        return QMA6100P_SINGLE_TAP;
    }
    if (status0 & 0x20) {  // Double tap (0x0A<5>)
        return QMA6100P_DOUBLE_TAP;
    }
    if (status0 & 0x10) {  // Triple tap (0x0A<4>)
        return QMA6100P_TRIPLE_TAP;
    }
    if (status1 & 0x01) {  // Quadruple tap (0x0B<0>)
        return 4;  // A quadruple tap is represented by 4
    }
    
    return QMA6100P_NO_TAP;
}

void app_hmi_init(int factory_version) {
    // Create the PIR result queue
    pir_result_queue = xQueueCreate(5, sizeof(pir_result_msg_t));
    if (pir_result_queue == NULL) {
        OLOG_ERROR("创建PIR结果队列失败\n");
        return;
    }

    // Create the timer command queue
    timer_cmd_queue = xQueueCreate(5, sizeof(timer_cmd_t));
    if (timer_cmd_queue == NULL) {
        OLOG_ERROR("创建定时器命令队列失败\n");
        return;
    }
    
    // Register the MQTT instruct callback
    // app_mqtt_register_instruct_cb(mqtt_instruct_callback);

    // Create the animation path queue
    s_gif_queue = xQueueCreate(GIF_QUEUE_SIZE, GIF_PATH_MAX_LEN);
    if (s_gif_queue == NULL) {
        OLOG_ERROR("创建动画路径队列失败");
        return;
    }

    // Create the interaction control queue
    interactive_queue = xQueueCreate(5, sizeof(interactive_msg_t));
    if (interactive_queue == NULL) {
        OLOG_ERROR("创建交互控制队列失败\n");
        return;
    }

    // Read the initial state from NVS and send it through the queue
    uint8_t value = 1;
    int len = 0;
    interactive_msg_t msg = {0};
    if (get_user_data_by_key("interactive", &value, &len) == ESP_OK) {
        msg.cmd = value ? INTERACTIVE_CMD_ENABLE : INTERACTIVE_CMD_DISABLE;
        xQueueSend(interactive_queue, &msg, 0);
    }

    // Initialize the RESET button
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << RESET_BUTTON_PIN),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    gpio_config(&io_conf);
    button_create(&reset_button_obj, _read_reset_button, reset_button_callback, NULL);

    pir_start(factory_version);

    // Create the accelerometer event queue
    _gensor_evt_queue = xQueueCreate(10, sizeof(uint32_t));
    if (_gensor_evt_queue == NULL) {
        OLOG_ERROR("创建G-sensor事件队列失败\n");
        return;
    }

    int gsensor_int1_pin;
    if (factory_version >= 118) {
        gsensor_int1_pin = GSENSOR_INT1_PIN_118;
    }else {
        gsensor_int1_pin = GSENSOR_INT1_PIN_OLD;
    }
    

    // Configure the accelerometer interrupt pin to detect level changes
    gpio_config_t io_conf_gsensor = {
        .intr_type = GPIO_INTR_ANYEDGE,  // Detect any level change
        .pin_bit_mask = (1ULL << gsensor_int1_pin),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&io_conf_gsensor));
    
    // Check the initial INT1 pin level
    int level = gpio_get_level(gsensor_int1_pin);
    OLOG_INFO("初始INT1引脚状态: %d", level);

    // Install the GPIO interrupt service
    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    ESP_ERROR_CHECK(gpio_isr_handler_add(gsensor_int1_pin, _isr_handler, (void*)gsensor_int1_pin));

    // Initialize the QMA6100P
    ESP_ERROR_CHECK(qma6100p_init());

    // Initialize tap detection
    ESP_ERROR_CHECK(qma6100p_tap_init());

    // Create PIR button objects
    for (int i = 0; i < PIR_SENSOR_AMOUNT; i++) {
        button_create(&pir_obj[i], _read_pir_state, pir_callback, (void *)i);
        button_set_longpress_time(&pir_obj[i], 1000);
    }
    
    // Mark the sensors as initialized
    sensors_initialized = true;
    
    // Initialize the timer module
    app_timer_register_callback(TIMER_PIR_COLLECT, thirty_min_timer_callback);
    app_timer_register_callback(TIMER_RANDOM_DELAY, random_delay_timer_callback);
    app_timer_register_callback(TIMER_COLLECT, collect_timer_callback);
    app_timer_register_callback(TIMER_MQTT_RESPONSE, mqtt_response_timer_callback);

    // Read the PIR interaction level from NVS
    uint8_t level_value = PIR_LEVEL_MEDIUM;
    int level_len = 0;
    if (get_user_data_by_key("pir_level", &level_value, &level_len) == ESP_OK) {
        if (level_value < PIR_LEVEL_MAX) {
            pir_interaction_level = (pir_interaction_level_t)level_value;
            OLOG_INFO("从NVS加载PIR交互等级: %d", pir_interaction_level);
        }
    } else {
        OLOG_INFO("使用默认PIR交互等级: %d", pir_interaction_level);
    }

    // Create the HMI task
    xTaskCreatePinnedToCore(_hmi_task, "hmi", 1024 * 4, NULL, 9, &_task_handle, 0);
    
    OLOG_INFO("app hmi init success (all sensors and components)");
}

void app_hmi_set_delay_state(bool state) {
    pir_collect_state.is_in_delay = state;
}

void app_hmi_set_interactive(uint8_t state) {
    interactive_msg_t msg = {
        .cmd = state ? INTERACTIVE_CMD_ENABLE : INTERACTIVE_CMD_DISABLE
    };
    if (xQueueSend(interactive_queue, &msg, pdMS_TO_TICKS(100)) != pdPASS) {
        OLOG_ERROR("发送交互控制消息失败");
    }
    // Save the state to NVS
    set_user_data_by_key("interactive", &state, sizeof(state));
}

esp_err_t app_hmi_send_gif_path(const char* path)
{
    if (path == NULL || s_gif_queue == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if (xQueueSend(s_gif_queue, path, pdMS_TO_TICKS(100)) != pdPASS) {
        OLOG_ERROR("发送动画路径失败");
        return ESP_FAIL;
    }
    return ESP_OK;
}

// ================ Tap handlers ================
// Handle a single tap
static void app_hmi_handle_single_tap(void)
{
    // OLOG_INFO("Single tap");
    // if(app_clock_is_alarm_triggered()) {
    //     app_clock_send_tap_event(1);
    //     return;
    // }
    if (in_which_scene().front_mode == scene_alarm) {
        alarm_send_tap_evnet(1);
        return;
    }
    ui_show_info_date();
}

// Handle a double tap
static void app_hmi_handle_double_tap(void)
{
    OLOG_INFO("双击");
    if(is_blufi_connected()) {
        extern int gss;
        extern QueueHandle_t _fpc_queue;
        if(gss == 1) {
            gss = -1;
            esp_blufi_send_custom_data((uint8_t *)"拍两下", strlen("拍两下"));
            uint8_t color[3] = {255, 255, 0};
            xQueueSend(_fpc_queue, &color, 0);
        }
    }
    // if(app_clock_is_alarm_triggered()) {
    //     app_clock_send_tap_event(2);
    if (in_which_scene().front_mode == scene_alarm) {
        alarm_send_tap_evnet(2);
    } else {
        if (in_which_scene().front_mode == scene_none && in_which_scene().background_mode[0] == scene_drop) {
            extern void app_show_drop_msg(void);
            app_show_drop_msg();
        }else{
            ui_save_current_gif();
            send_pir_mqtt_message(3);
        }
    }
}

// Handle a triple tap
static void app_hmi_handle_triple_tap(void)
{
    
}

// Check the tap delay from the main loop
static void app_hmi_check_tap_timeout(void)
{
    if (tap_pending) {
        uint32_t current_time = xTaskGetTickCount() * portTICK_PERIOD_MS;
        if ((current_time - tap_start_time) > TAP_WAIT_TIMEOUT_MS) {
            // The timeout identifies the tap as a single tap
            app_hmi_handle_single_tap();
            tap_pending = 0;
        }
    }
}

// Handle taps from the accelerometer interrupt
static void app_hmi_tap_handler(uint8_t int_src0, uint8_t int_src1) {
    uint32_t current_time = xTaskGetTickCount() * portTICK_PERIOD_MS;
    
    // Prioritize hardware double-tap events
    if (int_src0 & 0x20) {  // Double-tap signal
        app_hmi_handle_double_tap();
        tap_pending = 0;  
        return;  
    }
    
    if (int_src0 & 0x10) {  // Triple-tap signal
        app_hmi_handle_triple_tap();
        tap_pending = 0;
        return;
    }
    
    if (int_src0 & 0x80) {  // Single-tap signal
        if (tap_pending == 0) {
            // Enter the waiting state on the first tap
            tap_pending = 1;
            tap_start_time = current_time;
        } else {
            uint32_t interval = current_time - tap_start_time;
            
            if (interval < 1000) {
                app_hmi_handle_double_tap();
                tap_pending = 0;
            } else {
                // Start over if the interval is too long
                tap_pending = 1;
                tap_start_time = current_time;
            }
        }
    }
}

bool app_hmi_set_pir_level(pir_interaction_level_t level) {
    if (level >= PIR_LEVEL_MAX) {
        OLOG_ERROR("PIR交互等级参数无效: %d", level);
        return false;
    }
    
    pir_interaction_level = level;
    
    // Save to NVS
    uint8_t level_value = (uint8_t)level;
    esp_err_t err = set_user_data_by_key("pir_level", &level_value, sizeof(level_value));
    if (err != ESP_OK) {
        OLOG_ERROR("保存PIR交互等级到NVS失败: %s", esp_err_to_name(err));
        return false;
    }
    
    const char* level_names[] = {"","低", "中", "高"};
    OLOG_INFO("PIR交互等级已设置为: %s (%d)", level_names[level], level);
    
    return true;
}

pir_interaction_level_t app_hmi_get_pir_level(void) {
    return pir_interaction_level;
}

