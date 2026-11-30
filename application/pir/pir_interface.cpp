#include "pir_base.h"
#include "pir_adjust.h"

#include "obboto_bsp_config.h"

#include "esp_app_desc.h"
#include "esp_partition.h"

#include <string>

extern "C" {

static pir_base *pir_array[PIR_SENSOR_AMOUNT] = {0};

void pir_start(int factory_version) {
    if (factory_version >= 118) {
        pir_array[0] = new pir_adjust((gpio_num_t)PIR_1_PIN,(gpio_num_t)PIR_1_ADJ); 
        pir_array[1] = new pir_adjust((gpio_num_t)PIR_2_PIN,(gpio_num_t)PIR_2_ADJ); 
    }else {
        pir_array[0] = new pir_base((gpio_num_t)PIR_1_PIN); 
        pir_array[1] = new pir_base((gpio_num_t)PIR_2_PIN); 
    }
}

int pir_read_state(int idx) {
    if (idx >= 0 && idx < PIR_SENSOR_AMOUNT)
    {
        if (pir_array[idx] != nullptr) {
            return pir_array[idx]->pir_read_pin();
        }
    }
    return 0;
}

void pir_sensitive_adjustment(int sensitive_level,int idx) {
    if (idx >= 0 && idx < PIR_SENSOR_AMOUNT)
    {
        if (pir_array[idx] != nullptr) {
            return pir_array[idx]->pir_sensitive_adjustment(sensitive_level);
        }
    }
}

bool pir_is_trigger(int event) {
    if (pir_array[0] != nullptr) {
        return pir_array[0]->pir_is_trigger(event);
    }
    return false;
}

}