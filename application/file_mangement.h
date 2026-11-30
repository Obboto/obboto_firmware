#pragma once

#include "time.h"
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize the file management module
 * 
 * @return ESP_OK on success or another error code on failure
 */
esp_err_t app_file_management_init(void);

/**
 * @brief Pick a random file in the specified folder
 * 
 * @param folder_path Folder path, either absolute or relative to the SD card mount
 * @return Path to the selected file, or NULL on failure. The static buffer is overwritten by the next call.
 */
char* app_file_management_get_random_file(const char *folder_path);

/**
 * @brief Check whether a folder exists
 * 
 * @param folder_path Folder path
 * @return true if the folder exists
 * @return false if the folder does not exist
 */
bool app_file_management_folder_exists(const char *folder_path);

/**
 * @brief Get the number of files in a folder
 * 
 * @param folder_path Folder path
 * @return File count or -1 on error
 */
int app_file_management_get_file_count(const char *folder_path);

void file_delete_by_path(const char *path);


int check_fatfs_space(const char *path);

typedef enum {
	file_type_unknow = 0,
	file_type_gif,
	file_type_png,
}file_type_e;

file_type_e file_management_get_file_type(const char* file_path);

void file_update_timestamp_utc(const char *path);
time_t file_get_timestamp_local(const char *path);
time_t file_get_timestamp_utc(const char *path);

#ifdef __cplusplus
}
#endif