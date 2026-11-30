/*
 * @Date: 2025-05-29 16:06:11
 * @LastEditTime: 2025-06-06 15:07:30
 * @Description: Default file header. Set customMade in koroFileHeader (configuration at https://github.com/OBKoro1/koro1FileHeader/wiki/%E9%85%8D%E7%BD%AE)
 */
#pragma once

#include "esp_err.h"
#include <stdbool.h>
#include "cJSON.h"
#include "file_download.h"

// Status codes
#define STATUS_DOWNLOADING 1   // Downloading
#define STATUS_DOWNLOAD_SUCCESS 2       // Download succeeded
#define STATUS_DOWNLOAD_ERROR 3 // Download failed
#define STATUS_INSTALLING 4  // Updating
#define STATUS_INSTALL_SUCCESS 5  // Update succeeded




/**
 * @brief Report download status to the server
 * @param version Version number
 * @param status Status code, such as STATUS_SUCCESS
 * @param error_code Error code, or NULL if there is no error
 * @param describe Description, or NULL if no description is needed
 * @return ESP_OK on success or another value on failure
 */
esp_err_t submit_device_status(const char *version, int status, const char *error_code, const char *describe);

/**
 * @brief Report the device status to the server
 * 
 * @param status_name Device status name (required)
 * @param empty Whether the data is empty
 * @param json_data JSON data object to send
 * @return esp_err_t 
 */
esp_err_t upload_device_info(const char *status_name, bool empty, cJSON *json_data);

/**
 * @brief Update the file task status on the server
 * 
 * @param task_id Task ID
 * @param status Status code (1 = update succeeded, 2 = update failed)
 * @return ESP_OK on success or ESP_FAIL on failure
 */
esp_err_t submit_file_task_status(const char *task_id_str, int status);

/**
 * @brief Report a PIR event to the server
 * 
 * @param triggered_count Trigger count
 * @param pir1 PIR1 state
 * @param pir2 PIR2 state
 * @param pir3 PIR3 state
 * @return esp_err_t 
 */
esp_err_t send_pir_mqtt_message(uint8_t triggered_count,uint8_t pir1,uint8_t pir2,uint8_t pir3);


esp_err_t get_resource_paths(download_info_t* info);



void net_dispatch_init(void);
void net_submit_device_status(const char *version, int status, const char *error_code, const char *describe);
void net_upload_device_info(const char *status_name, bool empty, cJSON *json_data);
void net_upload_log_file(const char *file_name);


