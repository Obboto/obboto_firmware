/*
 * @Date: 2025-04-13 10:32:50
 * @LastEditTime: 2025-05-14 15:06:57
 * @Description: Default file header. Set customMade in koroFileHeader (configuration at https://github.com/OBKoro1/koro1FileHeader/wiki/%E9%85%8D%E7%BD%AE)
 */
#include "ntc.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "esp_system.h"
#include "driver/gpio.h"
#include "temperature_control.h"
#include "cJSON.h"
#include "system_manage.h"
#include "olog.h"
#include "app_ui.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "submit_status.h"
#include "app_scene.h"
// Add any other required headers

static const char *TAG = "TEMP_MONITOR";

// Temperature thresholds
#define HIGH_TEMP_THRESHOLD   75.0f  // High-temperature threshold (°C)
#define LOW_TEMP_THRESHOLD    45.0f  // Low-temperature threshold (°C)

//Temperature reported to the server
#define SEND_HIGH_TEMP   76.0f 
#define SEND_LOW_TEMP    40.0f 

// Defined in temperature_control.h
#define NVS_TEMP_NAMESPACE "temp_control"
#define NVS_TEMP_STATE_KEY "temp_state"

// Status flags
typedef enum {
    TEMP_STATE_NORMAL = 0,    // Normal temperature
    TEMP_STATE_OVERHEAT = 1,  // Overtemperature
} temp_state_t;

// Global variables
static temp_state_t current_temp_state = TEMP_STATE_NORMAL;
static TaskHandle_t temp_monitor_task_handle = NULL;
// Protect the state variables with a mutex
static SemaphoreHandle_t temp_state_mutex = NULL;

// Actions to take on overtemperature
static void _handle_overheat_condition(void) {
    OLOG_ERROR("超高温警告! 温度超过 %.1f°C", HIGH_TEMP_THRESHOLD);
    cJSON *data = cJSON_CreateObject();
    if (data == NULL) {
        OLOG_ERROR("创建JSON对象失败");
        return;
    }
    // Report the fixed high-temperature value to the server
    cJSON_AddNumberToObject(data, "temperature", SEND_HIGH_TEMP);
    // upload_device_info("working", false, data);
    net_upload_device_info("working", false, data);
    cJSON_Delete(data);
    close_other_mode();
    set_in_scene(scene_overhot);
    ui_show_gif("/sdcard/cartoon/states/hot1.gif", true, NULL);
    vTaskDelay(pdMS_TO_TICKS(5000));
    ui_clear();
    ui_show_gif("/sdcard/cartoon/states/hot2.gif", true, NULL);
    vTaskDelay(pdMS_TO_TICKS(60 *1000));
    ui_clear();
    OLOG_ERROR("系统高温事件已记录");
}

// Actions to take once the temperature returns to normal
static void _handle_normal_temperature(void) {
    OLOG_INFO("温度已恢复正常，当前低于 %.1f°C", LOW_TEMP_THRESHOLD);
    cJSON *data = cJSON_CreateObject();
    if (data == NULL) {
        OLOG_ERROR("创建JSON对象失败");
        return;
    }
    // Report the fixed low-temperature value to the server
    cJSON_AddNumberToObject(data, "temperature", SEND_LOW_TEMP);
    // upload_device_info("working", false, data);
    net_upload_device_info("working", false, data);
    cJSON_Delete(data);
    ui_clear();
    unset_in_scene();
    OLOG_INFO("系统温度已恢复正常");
}

// Temperature monitoring task
static void temperature_monitor_task(void *pvParameters) {
    float temperature = 0.0f;
    float temp_readings[3] = {0}; // Store multiple readings for averaging
    int sample_count = 0;
    temp_state_t prev_state = TEMP_STATE_NORMAL;
    
    // Read the current state and set prev_state safely
    if (xSemaphoreTake(temp_state_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        prev_state = current_temp_state;
        xSemaphoreGive(temp_state_mutex);
    }
    
    OLOG_INFO("温度监控任务已启动，当前状态: %d", prev_state);
    
    while (1) {
        // Read the current temperature
        if (ntc_get_temperature(&temperature) == ESP_OK) {
            // Apply the calibration offset
            temperature = temperature - 1.8f;
            
            // Log only on state changes or once per minute
            static uint32_t last_log_time = 0;
            uint32_t current_time = xTaskGetTickCount() / portTICK_PERIOD_MS;
            if (current_time - last_log_time > 60000) { // Once per minute
                temp_state_t current_state;
                if (xSemaphoreTake(temp_state_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
                    current_state = current_temp_state;
                    xSemaphoreGive(temp_state_mutex);
                }
                // OLOG_INFO("Current temperature: %.2f°C, state: %d", temperature, current_state);
                last_log_time = current_time;
            }
            
            // Use a moving average to reduce false alarms
            temp_readings[sample_count % 3] = temperature;
            sample_count++;
            
            // Wait for at least three samples before averaging
            if (sample_count >= 3) {
                float avg_temp = (temp_readings[0] + temp_readings[1] + temp_readings[2]) / 3.0f;
                
                // Read the current state
                temp_state_t current_state;
                if (xSemaphoreTake(temp_state_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
                    current_state = current_temp_state;
                    
                    // Process the state machine
                    switch (current_state) {
                        case TEMP_STATE_NORMAL:
                            // Enter the overtemperature state above the high threshold
                            if (avg_temp >= HIGH_TEMP_THRESHOLD) {
                                current_temp_state = TEMP_STATE_OVERHEAT;
                                xSemaphoreGive(temp_state_mutex);
                                _handle_overheat_condition();
                            } else {
                                xSemaphoreGive(temp_state_mutex);
                            }
                            break;
                            
                        case TEMP_STATE_OVERHEAT:
                            // Return to the normal state below the low threshold
                            if (avg_temp <= LOW_TEMP_THRESHOLD) {
                                current_temp_state = TEMP_STATE_NORMAL;
                                xSemaphoreGive(temp_state_mutex);
                                _handle_normal_temperature();
                            } else {
                                // The temperature is still above the low threshold. Adjust the response if needed for the measured temperature.
                                // Log less often
                                xSemaphoreGive(temp_state_mutex);
                                if (current_time - last_log_time > 60000) {
                                    OLOG_INFO("系统仍处于高温状态: %.2f°C", avg_temp);
                                }
                            }
                            break;
                            
                        default:
                            current_temp_state = TEMP_STATE_NORMAL;
                            xSemaphoreGive(temp_state_mutex);
                            break;
                    }
                    
                    // Acquire the mutex again to check for a state change
                    if (xSemaphoreTake(temp_state_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
                        // Save the new state to NVS when it changes
                        if (prev_state != current_temp_state) {
                            temp_state_t new_state = current_temp_state;
                            xSemaphoreGive(temp_state_mutex);
                            
                            nvs_handle_t nvs_handle;
                            if (nvs_open(NVS_TEMP_NAMESPACE, NVS_READWRITE, &nvs_handle) == ESP_OK) {
                                uint8_t state_to_save = (uint8_t)new_state;
                                esp_err_t err = nvs_set_blob(nvs_handle, NVS_TEMP_STATE_KEY, &state_to_save, sizeof(state_to_save));
                                if (err != ESP_OK) {
                                    OLOG_ERROR("保存温度状态失败: %s", esp_err_to_name(err));
                                }
                                nvs_commit(nvs_handle);
                                nvs_close(nvs_handle);
                                OLOG_INFO("温度状态变更并已保存: %d -> %d", prev_state, new_state);
                                prev_state = new_state;
                            }
                        } else {
                            xSemaphoreGive(temp_state_mutex);
                        }
                    }
                }
            }
        } else {
            OLOG_ERROR("读取温度失败");
        }
        
        // Check less often and vary the interval by state
        temp_state_t current_state;
        if (xSemaphoreTake(temp_state_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            current_state = current_temp_state;
            xSemaphoreGive(temp_state_mutex);
        } else {
            current_state = TEMP_STATE_NORMAL; // Safe default state
        }
        
        if (current_state == TEMP_STATE_OVERHEAT) {
            vTaskDelay(pdMS_TO_TICKS(10 * 1000)); // Check every 10 seconds in the overtemperature state
        } else {
            vTaskDelay(pdMS_TO_TICKS(60 * 1000)); // Check once per minute in the normal state
        }
    }
}

// Initialize temperature monitoring
esp_err_t temperature_control_init(void) {
    // Create the mutex
    temp_state_mutex = xSemaphoreCreateMutex();
    if (temp_state_mutex == NULL) {
        OLOG_ERROR("创建温度状态互斥锁失败");
        return ESP_FAIL;
    }
    
    // Ensure the NTC temperature sensor has been initialized
    // esp_err_t ret = ntc_init();
    // ESP_ERROR_CHECK(ret); // Use ESP_ERROR_CHECK as required by rule 4.1
    // if (ret != ESP_OK) {
    //     OLOG_ERROR("NTC temperature sensor initialization failed");
    //     vSemaphoreDelete(temp_state_mutex);
    //     temp_state_mutex = NULL;
    //     return ret;
    // }
    
    // Read and report the temperature immediately at startup
    float current_temp = 0;
    if (ntc_get_temperature(&current_temp) == ESP_OK) {
        current_temp -= 1.8f;  // Apply the offset
        OLOG_INFO("系统启动，当前温度: %.2f°C", current_temp);
        
        // Determine the temperature state while holding the mutex
        if (xSemaphoreTake(temp_state_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            if (current_temp >= HIGH_TEMP_THRESHOLD) {
                current_temp_state = TEMP_STATE_OVERHEAT;
                xSemaphoreGive(temp_state_mutex);
                OLOG_ERROR("系统启动时检测到高温状态: %.2f°C", current_temp);
            } else if (current_temp <= LOW_TEMP_THRESHOLD) {
                current_temp_state = TEMP_STATE_NORMAL;
                xSemaphoreGive(temp_state_mutex);
            } else {
                xSemaphoreGive(temp_state_mutex);
                // Use a conservative policy for temperatures between the two thresholds
                // Load the previous state from NVS, defaulting to normal if none was saved
                nvs_handle_t nvs_handle;
                esp_err_t ret = nvs_open(NVS_TEMP_NAMESPACE, NVS_READWRITE, &nvs_handle);
                if (ret == ESP_OK) {
                    uint8_t saved_state = TEMP_STATE_NORMAL;
                    size_t required_size = sizeof(saved_state);
                    ret = nvs_get_blob(nvs_handle, NVS_TEMP_STATE_KEY, &saved_state, &required_size);
                    
                    if (ret == ESP_OK && xSemaphoreTake(temp_state_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
                        current_temp_state = (temp_state_t)saved_state;
                        xSemaphoreGive(temp_state_mutex);
                        OLOG_INFO("温度处于中间区域(%.2f°C)，恢复上次状态: %d", 
                                current_temp, current_temp_state);
                    } else if (xSemaphoreTake(temp_state_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
                        xSemaphoreGive(temp_state_mutex);
                    }
                    nvs_close(nvs_handle);
                }
            }
        }
        

        cJSON *data = cJSON_CreateObject();
        if (data == NULL) {
            OLOG_ERROR("创建JSON对象失败");
            return ESP_FAIL;
        }
        
        // Report the fixed value for the current temperature state
        temp_state_t current_state;
        if (xSemaphoreTake(temp_state_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            current_state = current_temp_state;
            xSemaphoreGive(temp_state_mutex);
        } else {
            current_state = TEMP_STATE_NORMAL; // Safe default state
        }
        
        if (current_state == TEMP_STATE_OVERHEAT) {
            // Report the fixed high-temperature value if the device is still overheated at startup
            cJSON_AddNumberToObject(data, "temperature", SEND_HIGH_TEMP);
            // upload_device_info("working", false, data);
            net_upload_device_info("working", false, data);
            vTaskDelay(pdMS_TO_TICKS(500));
            close_other_mode();
            ui_show_gif("/sdcard/cartoon/hot/hot2.gif", true, NULL);
        } else {
            // Report the fixed low-temperature value if the temperature is normal at startup
            cJSON_AddNumberToObject(data, "temperature", SEND_LOW_TEMP);
            // upload_device_info("working", false, data);
            net_upload_device_info("working", false, data);
        }
        cJSON_Delete(data);
        
        // Save the current state to NVS
        if (xSemaphoreTake(temp_state_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            temp_state_t state_to_save_enum = current_temp_state;
            xSemaphoreGive(temp_state_mutex);
            
            nvs_handle_t nvs_handle;
            if (nvs_open(NVS_TEMP_NAMESPACE, NVS_READWRITE, &nvs_handle) == ESP_OK) {
                uint8_t state_to_save = (uint8_t)state_to_save_enum;
                esp_err_t err = nvs_set_blob(nvs_handle, NVS_TEMP_STATE_KEY, &state_to_save, sizeof(state_to_save));
                if (err != ESP_OK) {
                    OLOG_ERROR("保存温度状态失败: %s", esp_err_to_name(err));
                }
                nvs_commit(nvs_handle);
                nvs_close(nvs_handle);
            }
        }
    } else {
        OLOG_ERROR("系统启动时读取温度失败");
    }
    
    // Create the temperature monitoring task
    BaseType_t task_created = xTaskCreatePinnedToCore(
        temperature_monitor_task,
        "temp_monitor",
        4096,           // Allow enough stack space
        NULL,           // No argument
        3,              // Lower priority
        &temp_monitor_task_handle,
        0               // Run on core 0
    );
    
    if (task_created != pdPASS) {
        OLOG_ERROR("创建温度监控任务失败");
        vSemaphoreDelete(temp_state_mutex);
        temp_state_mutex = NULL;
        return ESP_FAIL;
    }
    
    OLOG_INFO("温度监控系统初始化成功");
    return ESP_OK;
}

// Stop temperature monitoring
esp_err_t temperature_control_deinit(void) {
    if (temp_monitor_task_handle != NULL) {
        vTaskDelete(temp_monitor_task_handle);
        temp_monitor_task_handle = NULL;
    }
    
    // Release the mutex
    if (temp_state_mutex != NULL) {
        vSemaphoreDelete(temp_state_mutex);
        temp_state_mutex = NULL;
    }
    
    // Release the other resources
    ntc_deinit();  
    
    OLOG_INFO("温度监控系统已停止");
    return ESP_OK;
}

//Disable the other modes
void close_other_mode(void) {
    OLOG_INFO("关闭其他模式");
    if(is_showing_gif_list()) {
        ui_show_list_stop();
    }
    if(is_playing_music_list()) {
        music_play_list_stop();
    }
    if(is_playing_music()) {
        app_music_stop();
    }
    if(is_showing_gif()) {
        ui_clear();
    }
    uint8_t app_model = 0;
    uint32_t data_size = sizeof(app_model);        
                                    // Check that the read succeeded first
    esp_err_t err = get_user_data_by_key("app_model", &app_model, &data_size);
    if (err != ESP_OK) {
        OLOG_ERROR("获取app_model失败，错误码: %d", err);
        // Give app_model a safe default
        app_model = 0;
    }
    if(app_model == 1) {
        ESP_LOGI("app_mqtt", "关闭时间显示");
        // app_show_time_deinit();
        ui_show_time_close();
    }else if(app_model == 2) {
        ui_show_list_stop();
        music_play_list_stop();
        ui_clear();
        vTaskDelay(pdMS_TO_TICKS(100));
        unset_in_scene();
        vTaskDelay(pdMS_TO_TICKS(100));
        OLOG_INFO("关闭音乐和gif");
    }else if(app_model == 3) {
        app_ui_music_deinit();
        vTaskDelay(pdMS_TO_TICKS(100));
        ui_clear();
        vTaskDelay(pdMS_TO_TICKS(100));
        unset_in_scene();
    }
}
