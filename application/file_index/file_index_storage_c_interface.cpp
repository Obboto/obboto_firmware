#include "file_index_storage_c_interface.h"
#include "file_index_storage.h"
#include <new>

// C API implementation
extern "C" {

file_index_storage_handle_t file_index_storage_create(uint8_t p_group_capacity, 
                                                     uint8_t file_name_max, 
                                                     uint8_t unit_capacity) {
    file_index_storage* storage = new(std::nothrow) file_index_storage(p_group_capacity, file_name_max, unit_capacity);
    if (storage == nullptr || !storage->is_valid()) {
        // Failed to create the object or allocate memory
        if (storage != nullptr) {
            delete storage;
        }
        return nullptr;
    }
    return static_cast<file_index_storage_handle_t>(storage);
}

void file_index_storage_destroy(file_index_storage_handle_t handle) {
    if (handle != nullptr) {
        file_index_storage* storage = static_cast<file_index_storage*>(handle);
        delete storage;
    }
}

bool file_index_storage_add_file(file_index_storage_handle_t handle, const char* file_name) {
    if (handle == nullptr || file_name == nullptr) {
        return false;
    }
    
    file_index_storage* storage = static_cast<file_index_storage*>(handle);
    return storage->add_new_file(file_name);
}

bool file_index_storage_pop_file(file_index_storage_handle_t handle, char* file_name) {
    if (handle == nullptr || file_name == nullptr) {
        return false;
    }
    
    file_index_storage* storage = static_cast<file_index_storage*>(handle);
    return storage->pop_old_file(file_name);
}

uint32_t file_index_storage_get_count(file_index_storage_handle_t handle) {
    if (handle == nullptr) {
        return 0;
    }
    
    file_index_storage* storage = static_cast<file_index_storage*>(handle);
    return storage->get_count();
}

bool file_index_storage_is_empty(file_index_storage_handle_t handle) {
    if (handle == nullptr) {
        return true;
    }
    
    file_index_storage* storage = static_cast<file_index_storage*>(handle);
    return storage->is_storage_empty();
}

} // extern "C"