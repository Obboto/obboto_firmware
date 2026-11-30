#pragma once
#include "pir_base.h"

class pir_adjust : public pir_base
{
private:
    gpio_num_t adj_pin;
public:
    pir_adjust() = delete;
    explicit pir_adjust(gpio_num_t pir_pin , gpio_num_t adj_pin);
    ~pir_adjust();

    void pir_sensitive_adjustment(int sensitive_level) override;
    bool pir_is_trigger(int event) override;
};