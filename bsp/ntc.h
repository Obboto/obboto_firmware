#pragma once 
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_err.h"
#include "esp_log.h"
#include "math.h"
#include "esp_adc_cal.h"
#include "driver/adc.h"
/**
 * @description: Initialize the NTC temperature sensor
 * @return {esp_err_t} ESP_OK on success or another error code on failure
 */
esp_err_t ntc_init(void);

/**
 * @description: Read the NTC temperature
 * @param {float*} temperature Temperature in degrees Celsius
 * @return {esp_err_t} ESP_OK on success or another error code on failure
 */
esp_err_t ntc_get_temperature(float* temperature);

/**
 * @description: Read the raw ADC value for debugging
 * @param {int*} adc_value Raw ADC value
 * @return {esp_err_t} ESP_OK on success or another error code on failure
 */
esp_err_t ntc_get_raw_adc(int* adc_value);

void ntc_deinit(void);