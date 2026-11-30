#pragma once

#include "driver/gpio.h"

#define BTN_EVENT_SIGNLE_CLICK 1
#define BTN_EVENT_LONG_HOLD 4

class pir_base
{
private:
    gpio_num_t pir_pin;
    
public:
    pir_base() = delete;
    explicit pir_base(gpio_num_t pir_pin);
    ~pir_base();
    int pir_read_pin(void);
    virtual void pir_sensitive_adjustment(int sensitive_level);
    virtual bool pir_is_trigger(int event);
};

inline pir_base::pir_base(gpio_num_t pir_pin) {
    this->pir_pin = pir_pin;
    // PIR GPIO configuration
    gpio_config_t io_conf_pir = {};
    io_conf_pir.intr_type = GPIO_INTR_DISABLE,
    io_conf_pir.pin_bit_mask = (1ULL << pir_pin),
    io_conf_pir.mode = GPIO_MODE_INPUT,
    io_conf_pir.pull_up_en = GPIO_PULLUP_DISABLE,
    io_conf_pir.pull_down_en = GPIO_PULLDOWN_ENABLE,
    gpio_config(&io_conf_pir);
}

inline pir_base::~pir_base(){
    gpio_reset_pin(pir_pin);
}

inline int pir_base::pir_read_pin(void) {
    if (gpio_get_level(pir_pin) == 1) {
        return 1;
    } else {
        return 0;
    }
}

inline void pir_base::pir_sensitive_adjustment(int sensitive_level) {
    printf("This firmware is for fixed PIR board\n");
}

inline bool pir_base::pir_is_trigger(int event) {
    if (event == BTN_EVENT_LONG_HOLD) {
        return true;
    }
    return false;
}