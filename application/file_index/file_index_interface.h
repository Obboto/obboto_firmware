#pragma once

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// Opaque pointer to a C++ object for use from C
typedef void* file_index_handle_t;

/**
 * Create a file_index object
 * @param folder_path Folder path
 * @param folder_config_size_B Configured folder capacity in bytes
 * @param allow_delete_file_nums_max Maximum number of files that may be deleted
 * @param p_group_capacity Group capacity
 * @param file_name_max Maximum filename length
 * @param unit_capacity Unit capacity
 * @return The file_index handle, or NULL on failure
 */
file_index_handle_t file_index_create(const char *folder_path, 
                                     uint32_t folder_config_size_B,
                                     uint32_t allow_delete_file_nums_max,
                                     uint8_t p_group_capacity,
                                     uint8_t file_name_max,
                                     uint8_t unit_capacity);

/**
 * Create a file_index object (simplified API, version 1)
 * @param folder_path Folder path
 * @param folder_config_size_B Configured folder capacity in bytes
 * @param allow_delete_file_nums_max Maximum number of files that may be deleted
 * @return The file_index handle, or NULL on failure
 */
file_index_handle_t file_index_create_simple(const char *folder_path,
                                            uint32_t folder_config_size_B,
                                            uint32_t allow_delete_file_nums_max);

/**
 * Create a file_index object (simplified API, version 2)
 * @param folder_path Folder path
 * @param folder_config_size_B Configured folder capacity in bytes
 * @return The file_index handle, or NULL on failure
 */
file_index_handle_t file_index_create_basic(const char *folder_path,
                                           uint32_t folder_config_size_B);

/**
 * Destroy a file_index object
 * @param handle file_index handle
 */
void file_index_destroy(file_index_handle_t handle);

/**
 * Check whether a new file should be added
 * @param handle file_index handle
 * @param file_size_B File size in bytes
 * @return true if the file can be added, false otherwise
 */
bool file_index_require_add_new_file(file_index_handle_t handle, uint32_t file_size_B);

/**
 * Add a new file
 * @param handle file_index handle
 * @param file_name Filename
 * @return true if the file was added, false otherwise
 */
bool file_index_add_new_file(file_index_handle_t handle, const char *file_name);

bool file_index_add_new_file_info(file_index_handle_t handle, const char *file_name, long long time, int file_size);
bool file_index_load_all_file_info(file_index_handle_t handle);
void file_index_print_all_file_info(file_index_handle_t handle);

/**
 * Get used space
 * @param handle file_index handle
 * @return Used space in bytes
 */
uint32_t file_index_get_used_space(file_index_handle_t handle);

/**
 * Get total space
 * @param handle file_index handle
 * @return Total space in bytes
 */
uint32_t file_index_get_total_space(file_index_handle_t handle);

/**
 * Get available space
 * @param handle file_index handle
 * @return Available space in bytes
 */
uint32_t file_index_get_available_space(file_index_handle_t handle);

/**
 * Get the maximum number of files that may be deleted
 * @param handle file_index handle
 * @return Maximum number of files that may be deleted
 */
uint8_t file_index_get_max_delete_files(file_index_handle_t handle);

/**
 * Get the folder path
 * @param handle file_index handle
 * @return Folder path
 */
const char* file_index_get_folder_path(file_index_handle_t handle);

/**
 * Get the file count
 * @param handle file_index handle
 * @return File count
 */
uint32_t file_index_get_file_count(file_index_handle_t handle);

/**
 * Check whether storage is empty
 * @param handle file_index handle
 * @return true if storage is empty, false otherwise
 */
bool file_index_is_storage_empty(file_index_handle_t handle);

/**
 * Get the number of storage units
 * @param handle file_index handle
 * @return Number of storage units
 */
uint8_t file_index_get_storage_unit_count(file_index_handle_t handle);

/**
 * Check whether storage is valid
 * @param handle file_index handle
 * @return true if storage is valid, false otherwise
 */
bool file_index_is_storage_valid(file_index_handle_t handle);

#ifdef __cplusplus
}
#endif