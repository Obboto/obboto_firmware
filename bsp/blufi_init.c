/*
 * SPDX-FileCopyrightText: 2021-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Unlicense OR CC0-1.0
 */

#include <stdio.h>
#include "esp_err.h"
#include "esp_blufi_api.h"
#include "esp_log.h"
#include "esp_blufi.h"
#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_bt_device.h"


esp_err_t esp_blufi_host_init(void)
{
    int ret;
    ret = esp_bluedroid_init();
    if (ret) {
        ESP_LOGE("blufi_init", "%s init bluedroid failed: %s\n", __func__, esp_err_to_name(ret));
        return ESP_FAIL;
    }

    ret = esp_bluedroid_enable();
    if (ret) {
        ESP_LOGE("blufi_init", "%s init bluedroid failed: %s\n", __func__, esp_err_to_name(ret));
        return ESP_FAIL;
    }
    ESP_LOGI("blufi_init", "BD ADDR: "ESP_BD_ADDR_STR"\n", ESP_BD_ADDR_HEX(esp_bt_dev_get_address()));

    return ESP_OK;

}

esp_err_t esp_blufi_host_deinit(void)
{
    esp_err_t ret;
    
    // Deinitialize the BluFi profile first
    ret = esp_blufi_profile_deinit();
    if(ret != ESP_OK) {
        ESP_LOGE("blufi_init", "%s blufi profile deinit failed: %s\n", __func__, esp_err_to_name(ret));
        return ret;
    }

    // Check the Bluedroid state
    if (esp_bluedroid_get_status() == ESP_BLUEDROID_STATUS_ENABLED) {
        ret = esp_bluedroid_disable();
        if (ret != ESP_OK) {
            ESP_LOGE("blufi_init", "%s disable bluedroid failed: %s\n", __func__, esp_err_to_name(ret));
            return ret;
        }
    }

    if (esp_bluedroid_get_status() == ESP_BLUEDROID_STATUS_INITIALIZED) {
        ret = esp_bluedroid_deinit();
        if (ret != ESP_OK) {
            ESP_LOGE("blufi_init", "%s deinit bluedroid failed: %s\n", __func__, esp_err_to_name(ret));
            return ret;
        }
    }
    
    return ESP_OK;
}

esp_err_t esp_blufi_gap_register_callback(void)
{
   int rc;
   rc = esp_ble_gap_register_callback(esp_blufi_gap_event_handler);
    if(rc){
        return rc;
    }
    return esp_blufi_profile_init();
}

esp_err_t esp_blufi_host_and_cb_init(esp_blufi_callbacks_t *example_callbacks)
{
    esp_err_t ret = ESP_OK;

    ret = esp_blufi_host_init();
    if (ret) {
        ESP_LOGE("blufi_init", "%s initialise host failed: %s\n", __func__, esp_err_to_name(ret));
        return ret;
    }

    ret = esp_blufi_register_callbacks(example_callbacks);
    if(ret){
        ESP_LOGE("blufi_init", "%s blufi register failed, error code = %x\n", __func__, ret);
        return ret;
    }

    ret = esp_blufi_gap_register_callback();
    if(ret){
        ESP_LOGE("blufi_init", "%s gap register failed, error code = %x\n", __func__, ret);
        return ret;
    }

    return ESP_OK;

}

esp_err_t esp_blufi_controller_init() {
    esp_err_t ret = ESP_OK;

    esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    ret = esp_bt_controller_init(&bt_cfg);
    if (ret) {
        ESP_LOGE("blufi_init", "%s initialize bt controller failed: %s\n", __func__, esp_err_to_name(ret));
        return ret;
    }

    ret = esp_bt_controller_enable(ESP_BT_MODE_BLE);
    if (ret) {
        ESP_LOGE("blufi_init", "%s enable bt controller failed: %s\n", __func__, esp_err_to_name(ret));
        return ret;
    }
    return ret;
}

esp_err_t esp_blufi_controller_deinit() {
     esp_err_t ret = ESP_OK;

    // Check the controller state
    if (esp_bt_controller_get_status() == ESP_BT_CONTROLLER_STATUS_ENABLED) {
        ret = esp_bt_controller_disable();
        if (ret != ESP_OK) {
            ESP_LOGE("blufi_init", "%s disable bt controller failed: %s\n", __func__, esp_err_to_name(ret));
            return ret;
        }
    }

    if (esp_bt_controller_get_status() == ESP_BT_CONTROLLER_STATUS_INITED) {
        ret = esp_bt_controller_deinit();
        if (ret != ESP_OK) {
            ESP_LOGE("blufi_init", "%s deinit bt controller failed: %s\n", __func__, esp_err_to_name(ret));
            return ret;
        }
    }

    return ret;
}
