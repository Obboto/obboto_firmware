#include "file_index_interface.h"
#include "file_index.h"
#include <new>

// C API implementation
extern "C" {

file_index_handle_t file_index_create(const char *folder_path, 
                                     uint32_t folder_config_size_B,
                                     uint32_t allow_delete_file_nums_max,
                                     uint8_t p_group_capacity,
                                     uint8_t file_name_max,
                                     uint8_t unit_capacity) {
    if (folder_path == nullptr) {
        return nullptr;
    }
    
    file_index* obj = new(std::nothrow) file_index(folder_path, folder_config_size_B, 
                                                   allow_delete_file_nums_max, p_group_capacity, 
                                                   file_name_max, unit_capacity);
    return static_cast<file_index_handle_t>(obj);
}

file_index_handle_t file_index_create_simple(const char *folder_path,
                                            uint32_t folder_config_size_B,
                                            uint32_t allow_delete_file_nums_max) {
    if (folder_path == nullptr) {
        return nullptr;
    }
    
    file_index* obj = new(std::nothrow) file_index(folder_path, folder_config_size_B, 
                                                   allow_delete_file_nums_max);
    return static_cast<file_index_handle_t>(obj);
}

file_index_handle_t file_index_create_basic(const char *folder_path,
                                           uint32_t folder_config_size_B) {
    if (folder_path == nullptr) {
        return nullptr;
    }
    
    file_index* obj = new(std::nothrow) file_index(folder_path, folder_config_size_B);
    return static_cast<file_index_handle_t>(obj);
}

void file_index_destroy(file_index_handle_t handle) {
    if (handle != nullptr) {
        file_index* obj = static_cast<file_index*>(handle);
        delete obj;
    }
}

bool file_index_require_add_new_file(file_index_handle_t handle, uint32_t file_size_B) {
    if (handle == nullptr) {
        return false;
    }
    
    file_index* obj = static_cast<file_index*>(handle);
    return obj->require_add_new_file(file_size_B);
}

bool file_index_add_new_file(file_index_handle_t handle, const char *file_name) {
    if (handle == nullptr || file_name == nullptr) {
        return false;
    }
    
    file_index* obj = static_cast<file_index*>(handle);
    return obj->add_new_file(file_name);
}

bool file_index_add_new_file_info(file_index_handle_t handle, const char *file_name, long long time, int file_size) {
    if (handle == nullptr || file_name == nullptr) {
        return false;
    }
    
    file_index* obj = static_cast<file_index*>(handle);
    return obj->add_new_file(file_name , time , file_size);
}

bool file_index_load_all_file_info(file_index_handle_t handle) {
    if (handle == nullptr) {
        return false;
    }
    
    file_index* obj = static_cast<file_index*>(handle);
    return obj->load_all_file_info();
}

void file_index_print_all_file_info(file_index_handle_t handle) {
    if (handle == nullptr) {
        return;
    }
    
    file_index* obj = static_cast<file_index*>(handle);
    obj->print_all_file_info();
}

// Implementation of the new test API
uint32_t file_index_get_used_space(file_index_handle_t handle) {
    if (!handle) {
        return 0;
    }
    
    file_index* index = static_cast<file_index*>(handle);
    return index->get_used_space();
}

uint32_t file_index_get_total_space(file_index_handle_t handle) {
    if (!handle) {
        return 0;
    }
    
    file_index* index = static_cast<file_index*>(handle);
    return index->get_total_space();
}

uint32_t file_index_get_available_space(file_index_handle_t handle) {
    if (!handle) {
        return 0;
    }
    
    file_index* index = static_cast<file_index*>(handle);
    return index->get_available_space();
}

uint8_t file_index_get_max_delete_files(file_index_handle_t handle) {
    if (!handle) {
        return 0;
    }
    
    file_index* index = static_cast<file_index*>(handle);
    return index->get_max_delete_files();
}

const char* file_index_get_folder_path(file_index_handle_t handle) {
    if (!handle) {
        return nullptr;
    }
    
    file_index* index = static_cast<file_index*>(handle);
    return index->get_folder_path();
}

uint32_t file_index_get_file_count(file_index_handle_t handle) {
    if (!handle) {
        return 0;
    }
    
    file_index* index = static_cast<file_index*>(handle);
    return index->get_file_count();
}

bool file_index_is_storage_empty(file_index_handle_t handle) {
    if (!handle) {
        return true;
    }
    
    file_index* index = static_cast<file_index*>(handle);
    return index->is_storage_empty();
}

uint8_t file_index_get_storage_unit_count(file_index_handle_t handle) {
    if (!handle) {
        return 0;
    }
    
    file_index* index = static_cast<file_index*>(handle);
    return index->get_storage_unit_count();
}

bool file_index_is_storage_valid(file_index_handle_t handle) {
    if (!handle) {
        return false;
    }
    
    file_index* index = static_cast<file_index*>(handle);
    return index->is_storage_valid();
}

void file_index_sort(file_index_handle_t handle) {
    if (!handle) {
        return ;
    }
    
    file_index* index = static_cast<file_index*>(handle);
    index->file_index_sort();
}


}