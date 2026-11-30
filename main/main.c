#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/timers.h"

#include "olog.h"
#include "console.h"
#include "system_manage.h"
#include "update_token.h"
#include "temperature_control.h"

#include "app_blufi.h"
#include "logo_led.h"
#include "app_music.h"
#include "app_hmi.h"
#include "app_behavior.h"
#include "file_download.h"
#include "file_mangement.h"
// #include "app_drop.h"
#include "alarm_interface.h"
#include "obbo_mqtt_interface.h"

#include "esp_app_desc.h"
#include "esp_partition.h"

#define CONSOLE_UART_BAUD   115200

#define BOOT_GIF_PATH   "/sdcard/cartoon/general/26.gif"
#define CONNECT_SERVER_FAIL_GIF_PATH   "/sdcard/cartoon/states/wififail.gif"

void app_main(void) {
    int factory_version = 0;
    {
    esp_app_desc_t *info_p = NULL;
    esp_app_desc_t info = {
        .version = "unknow",
    };
    if (info_p == NULL) {
        const esp_partition_t * factory= esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, NULL);
        int retry = 3;
        esp_err_t res = ESP_FAIL;
        do {
            res = esp_ota_get_partition_description(factory, &info);
        } while(res != ESP_OK && retry-- < 3);
        if (res == ESP_OK) {
            info_p = &info;
        }
    }
    factory_version = (info_p->version[0]- '0')*100 + (info_p->version[2]- '0')*10 + (info_p->version[4]- '0');
    
    }
    
    int sys_ret = system_init(factory_version);
    OLOG_INFO("factory partation app%d" , factory_version);

    extern void start_build_file_index(const char *folder_path);
    start_build_file_index("/sdcard/cartoon/creation");

    //PCBA Test
    // RX GPIO configuration
    gpio_config_t io_conf_pir = {
        .intr_type = GPIO_INTR_DISABLE,
        .pin_bit_mask = (1ULL << DEBUG_UART_RX),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
    };
    gpio_config(&io_conf_pir);
    if (gpio_get_level(DEBUG_UART_RX) == 0) {
        // When pressed
        vTaskDelay(pdMS_TO_TICKS(100));
        if (gpio_get_level(DEBUG_UART_RX) == 0) {
            extern void pcba_reset_btn_init(void);
            extern void ws2812_screen_clear(uint8_t color[3]);
            extern void button_tick(uint16_t period_ms);
            ESP_LOGI("PCBA","rx pressed");
            logo_led_init();
            pcba_reset_btn_init();
            app_music_init();
            vTaskDelay(pdMS_TO_TICKS(200));
            logo_led_blink(COLOR_WHITE, 1000, 1000, -1, NULL);

            uint8_t color[3] = {255, 255, 255};
            uint8_t clear[3] = {0, 0, 0};
            if (sys_ret == -5) {
                ws2812_screen_clear(color);
                ESP_LOGI("PCBA","gss GG");
                while (1) {
                    vTaskDelay(1*1000);
                }
            }
            for(int i = 0 ; i<3 ; i++){
                ws2812_screen_clear(color);
                vTaskDelay(1*1000);
                ws2812_screen_clear(clear);
                vTaskDelay(1*1000);
            }
            logo_led_off();


            while (1) {
                button_tick(50);
                vTaskDelay(pdMS_TO_TICKS(10));
            }
            
        }
    }
    gpio_reset_pin(DEBUG_UART_RX);
     
    console_init(CONSOLE_UART_BAUD);

    // hmi: reset button & pir & gsensor
    app_hmi_init(factory_version);
    app_timer_init();
    
    // logo
    logo_led_init();
    vTaskDelay(pdMS_TO_TICKS(200));
    logo_led_blink(COLOR_WHITE, 1000, 1000, -1, NULL);

    // clock
    // app_clock_init();
    alarm_start();
    // ui screen
    app_ui_init();
    // show power on gif
    ui_show_gif(BOOT_GIF_PATH, false, CLEAR_AFTER_SHOW);
    vTaskDelay(pdMS_TO_TICKS(4000));

    // check system
    if (sys_ret < 0) {
        logo_led_blink(COLOR_RED, 1000, 1000, -1, NULL);
        char buff[20];
        snprintf(buff, sizeof(buff), "ERROR%d", sys_ret);
        ui_clear_string();
        ui_show_string(40, 0, buff, COLOR_RED, FONT_1206);
        ui_enable_string();
        ui_flush();
        OLOG_ERROR("system error %d", sys_ret);
        while(1) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }

    // check ID
    const bool backend_configured = get_server_url()[0] != '\0';
    const device_info_t *device_info = get_device_info();
    if (backend_configured && strlen(device_info->device_id) != 32) {
        logo_led_blink(COLOR_RED, 1000, 1000, -1, NULL);
        ui_clear_string();
        ui_show_string(40, 0, "NO AUTH", COLOR_RED, FONT_1206);
        ui_enable_string();
        ui_flush();
        while(1) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    };

    // music
    app_music_init();
    app_hmi_set_interactive(0);
    // reset factory
    uint32_t value = 1;
    uint32_t len = sizeof(value);
    if (get_user_data_by_key("factory_reset", &value, &len) != ESP_OK) {
        OLOG_ERROR("get factory_reset fail");
    }
    OLOG_INFO("factory_reset value: %d", value);

    // wifi and blufi
    app_wifi_init();
    if (value == 1) {
        OLOG_INFO("last is refect reset, open bluf");
        app_blufi_open();
        while (!is_net_connected()) {
            vTaskDelay(pdMS_TO_TICKS(200));
        }
    } else {
        app_wifi_connect();
        while (!is_wifi_connected()) {
            vTaskDelay(pdMS_TO_TICKS(200));
        }
        // token
        while (backend_configured && update_token() != ESP_OK) {
            OLOG_ERROR("update_token fail");
            ui_show_gif(CONNECT_SERVER_FAIL_GIF_PATH, true, CLEAR_AFTER_SHOW);
            vTaskDelay(pdMS_TO_TICKS(8000));
        }
    }
    if (backend_configured) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        creat_token_timer();
        net_dispatch_init();
        log_init_timer_after_ntp();
        obbo_mqtt_start();
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    // resource
    file_download_init();
    if (backend_configured) {
        download_resources();
    }
    file_background_download_init();
    vTaskDelay(pdMS_TO_TICKS(1000));

    //Drop feature
    // app_drop_msg_init();
    
    app_hmi_set_interactive(1);

    
    temperature_control_init();
    app_behavior_init();

    //File index tests
    // extern void start_file_index_storage_test();
    // sdcard_init();
    // start_file_index_storage_test();
    
}

