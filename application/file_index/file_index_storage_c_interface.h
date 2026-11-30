#ifndef FILE_INDEX_STORAGE_C_INTERFACE_H
#define FILE_INDEX_STORAGE_C_INTERFACE_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>

// Opaque pointer to a C++ object for use from C
typedef void* file_index_storage_handle_t;

/**
 * Create a file index storage instance
 * @param p_group_capacity Pointer group capacity (maximum number of units)
 * @param file_name_max Maximum filename length
 * @param unit_capacity Maximum number of filenames stored in one unit
 * @return The storage handle, or NULL on failure
 */
file_index_storage_handle_t file_index_storage_create(uint8_t p_group_capacity, 
                                                     uint8_t file_name_max, 
                                                     uint8_t unit_capacity);

/**
 * Destroy the file index storage instance
 * @param handle Storage instance handle
 */
void file_index_storage_destroy(file_index_storage_handle_t handle);

/**
 * Add a filename to storage
 * @param handle Storage instance handle
 * @param file_name Filename
 * @return true on success, false on failure
 */
bool file_index_storage_add_file(file_index_storage_handle_t handle, const char* file_name);

/**
 * Take the oldest filename out of storage
 * @param handle Storage instance handle
 * @param file_name Output buffer for the retrieved filename
 * @return true on success, false if the queue is empty
 */
bool file_index_storage_pop_file(file_index_storage_handle_t handle, char* file_name);

/**
 * Get the current stored file count for testing
 * @param handle Storage instance handle
 * @return Current number of stored files
 */
uint32_t file_index_storage_get_count(file_index_storage_handle_t handle);

/**
 * Check whether storage is empty
 * @param handle Storage instance handle
 * @return true if empty, false otherwise
 */
bool file_index_storage_is_empty(file_index_storage_handle_t handle);

#ifdef __cplusplus
}
#endif

#endif // FILE_INDEX_STORAGE_C_INTERFACE_H