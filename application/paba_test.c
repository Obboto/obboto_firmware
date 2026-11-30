#include "mod_button.h"
#include "driver/gpio.h"
#include "logo_led.h"
#include "obboto_bsp_config.h"
#include "esp_log.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static uint8_t _read_reset_button(void *arg) {
    if (gpio_get_level(RESET_BUTTON_PIN) == 0) {
        return 1;
    } else {
        return 0;
    }
}

static void reset_button_callback(uint8_t event, void *arg) {
    // OLOG_INFO("reset_button_callback, event %d", event);
    if (event == BTN_EVENT_SIGNLE_CLICK)
    {
        extern void factory_audio_test(void);
        factory_audio_test();
        ESP_LOGI("PCBA","BTN_EVENT_SIGNLE_CLICK");
    } else if (event == BTN_EVENT_DOUBLE_CLICK) {
        ESP_LOGI("PCBA","BTN_EVENT_DOUBLE_CLICK");
    } else if (event == BTN_EVENT_LONG_HOLD) {
        logo_led_blink(COLOR_RED, 1000, 1000, -1, NULL);
        ESP_LOGI("PCBA","BTN_EVENT_LONG_HOLD");
        vTaskDelay(pdMS_TO_TICKS(1000));
        logo_led_off();
    } 
}

void pcba_reset_btn_init(void) {
    // Initialize the RESET button
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << RESET_BUTTON_PIN),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    gpio_config(&io_conf);
    static button_obj_t reset_button_obj;
    button_create(&reset_button_obj, _read_reset_button, reset_button_callback, NULL);
    button_set_longpress_time(&reset_button_obj, 2000);
}