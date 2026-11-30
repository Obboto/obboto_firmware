#include "ntc.h"
#include "driver/adc.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include <math.h>

static const char *TAG = "ntc";

// ADC configuration
#define NTC_ADC_UNIT         ADC_UNIT_2
#define NTC_ADC_CHANNEL      ADC_CHANNEL_8    // GPIO19 -> ADC1_CH8
#define NTC_ADC_ATTEN        ADC_ATTEN_DB_11  // 11 dB attenuation with a range of 0-3.3 V
#define NTC_ADC_BITWIDTH     ADC_BITWIDTH_12

// NTC parameters
#define NTC_B                3950.0f    // B coefficient
#define NTC_R25              10000.0f   // Resistance at 25°C (10 kOhm)
#define NTC_T25              298.15f    // Temperature in kelvin at 25°C
#define NTC_PULLUP_R         10000.0f   // Pull-up resistor
#define VDD                  3300.0f    // Supply voltage in mV

static adc_oneshot_unit_handle_t adc2_handle;
static adc_cali_handle_t adc_cali_handle = NULL;


/**
 * @description: NTC temperature sampling task
 * Read and log the temperature every two seconds
 * 
 * @note: The task runs on core 0 at priority 5.
 * @note: The temperature includes a calibration offset of -1.8°C.
 */
void ntc_task(void){
    float temp;
    while(1){
            if (ntc_get_temperature(&temp) == ESP_OK) {
            temp= temp-1.8;//Reduce measurement error
            ESP_LOGI(TAG, "Temperature: %.2f°C", temp);
        }
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
}

/**
 * @description: Initialize the NTC temperature sensor.
 * 1. Initialize the ADC oneshot unit.
 * 2. Configure the channel attenuation and bit width.
 * 3. Create and configure the ADC calibration scheme.
 * 
 * @return {esp_err_t}
 *  - ESP_OK on successful initialization
 *  - Other error codes indicate that ADC initialization, configuration, or calibration failed.
 * 
 * @note: ADC calibration uses curve fitting.
 */
esp_err_t ntc_init(void)
{
    // 1. Initialize the ADC.
    adc_oneshot_unit_init_cfg_t init_config = {
        .unit_id = NTC_ADC_UNIT,
        .ulp_mode = ADC_ULP_MODE_DISABLE,
    };
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&init_config, &adc2_handle));

    // 2. Configure the ADC channel.
    adc_oneshot_chan_cfg_t config = {
        .atten = NTC_ADC_ATTEN,
        .bitwidth = NTC_ADC_BITWIDTH,
    };
    ESP_ERROR_CHECK(adc_oneshot_config_channel(adc2_handle, NTC_ADC_CHANNEL, &config));

    // 3. Calibrate the ADC.
    adc_cali_curve_fitting_config_t cali_config = {
        .unit_id = NTC_ADC_UNIT,
        .atten = NTC_ADC_ATTEN,
        .bitwidth = NTC_ADC_BITWIDTH,
    };
    ESP_ERROR_CHECK(adc_cali_create_scheme_curve_fitting(&cali_config, &adc_cali_handle));

    ESP_LOGI(TAG, "NTC temperature sensor initialized");

    //Create the temperature sampling task
    // xTaskCreatePinnedToCore(ntc_task,"nac_task",2048*2,NULL,5,NULL,0);
    return ESP_OK;
}

/**
 * @description: Read the current temperature.
 * 1. Take several ADC samples and average them.
 * 2. Convert the ADC reading to a voltage.
 * 3. Calculate the NTC resistance.
 * 4. Use the B equation to calculate the temperature.
 * 
 * @param {float*} temperature Output for the calculated temperature
 * 
 * @return {esp_err_t}
 *  - ESP_OK if the temperature read succeeds
 *  - Other error codes indicate that the ADC read or conversion failed.
 * 
 * @note: Sampling parameters
 *  - Four samples
 *  - Pull-up resistance NTC_PULLUP_R
 *  - B coefficient NTC_B
 *  - Nominal resistance at 25°C NTC_R25
 */
esp_err_t ntc_get_temperature(float* temperature)
{
    // 1. Average several samples.
    const int SAMPLE_COUNT = 4;
    int adc_sum = 0;
    int voltage_sum = 0;

    for(int i = 0; i < SAMPLE_COUNT; i++) {
        int adc_raw;
        int voltage;
        
        if (adc_oneshot_read(adc2_handle, NTC_ADC_CHANNEL, &adc_raw) == ESP_OK &&
            adc_cali_raw_to_voltage(adc_cali_handle, adc_raw, &voltage) == ESP_OK) {
            adc_sum += adc_raw;
            voltage_sum += voltage;
        }
    }

    int adc_avg = adc_sum / SAMPLE_COUNT;
    float voltage = voltage_sum / SAMPLE_COUNT;  // mV

    // 2. Calculate the NTC resistance.
    float ntc_r = NTC_PULLUP_R * voltage / (VDD - voltage);
    
    // 3. Use the B equation to calculate the temperature.
    *temperature = 1.0f / (1.0f/NTC_T25 + logf(ntc_r/NTC_R25)/NTC_B) - 273.15f;

    // ESP_LOGI(TAG, "ADC avg: %d, Voltage: %.1fmV", adc_avg, voltage);
    // ESP_LOGI(TAG, "NTC_R: %.2f ohm, Temperature: %.1f°C", ntc_r, *temperature);
    
    return ESP_OK;
}

/**
 * @description: Free the NTC temperature sensor resources.
 * 1. Delete the ADC calibration scheme.
 * 2. Delete the ADC oneshot unit.
 * 
 * @note: Call before shutdown to release the resources.
 */
void ntc_deinit(void)
{
    if (adc_cali_handle) {
        adc_cali_delete_scheme_curve_fitting(adc_cali_handle);
    }
    adc_oneshot_del_unit(adc2_handle);
}

