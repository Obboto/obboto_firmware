#include "pir_adjust.h"

#include "olog.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

pir_adjust::pir_adjust(gpio_num_t pir_pin , gpio_num_t adj_pin)
    :pir_base(pir_pin) , adj_pin(adj_pin) {
    // PIR sensitivity GPIO configuration
    gpio_config_t io_conf_pir_adj = {};
    io_conf_pir_adj.intr_type = GPIO_INTR_DISABLE;
    io_conf_pir_adj.pin_bit_mask = (1ULL << adj_pin);
    io_conf_pir_adj.mode = GPIO_MODE_OUTPUT;
    io_conf_pir_adj.pull_up_en = GPIO_PULLUP_ENABLE;
    io_conf_pir_adj.pull_down_en = GPIO_PULLDOWN_DISABLE;
    gpio_config(&io_conf_pir_adj);

    pir_sensitive_adjustment(10);
}

pir_adjust::~pir_adjust() {
    gpio_reset_pin(adj_pin);
}

void pir_adjust::pir_sensitive_adjustment(int sensitive_level){
    if (sensitive_level < 1 || sensitive_level > 10) {
        OLOG_WARN("illegal sensitive level");
        return;
    }
    
    gpio_set_level(adj_pin, 0);
    vTaskDelay(pdMS_TO_TICKS(50));
    gpio_set_level(adj_pin, 1);
    vTaskDelay(pdMS_TO_TICKS(10*sensitive_level));
    gpio_set_level(adj_pin, 0);
    vTaskDelay(pdMS_TO_TICKS(25));
    gpio_set_level(adj_pin, 1);
}

bool pir_adjust::pir_is_trigger(int event) {
    if (event == BTN_EVENT_SIGNLE_CLICK) {
        return true;
    }
    return false;
}
