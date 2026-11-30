#pragma once

#include "file_index_storage.h"
#include <cstring>
#include <cstdint>

class file_index
{
private:
    char folder_path[32] = {0};//index folder path
    const uint32_t folder_config_size_B = 0;
    uint32_t folder_used_size_B = 0;
    const uint8_t allow_delete_file_nums_max = 0;

    file_index_storage storage;

    uint32_t get_file_size(const char *full_file_name);
    bool delete_oldest_file(void);

    bool have_idle_space(uint32_t file_size_B);
    bool get_file_fullname(const char* file_name , char *full_file_name);
public:
    file_index() = delete;

    file_index(const char *folder_path,uint32_t folder_config_size_B,uint32_t allow_delete_file_nums_max,
               uint8_t p_group_capacity,uint8_t file_name_max,uint8_t unit_capacity)
    :folder_config_size_B(folder_config_size_B),
     allow_delete_file_nums_max(allow_delete_file_nums_max),
     storage(p_group_capacity, file_name_max, unit_capacity)
    {
        std::strncpy(this->folder_path,folder_path,sizeof(this->folder_path)-1);
    }


    file_index(const char *folder_path,uint32_t folder_config_size_B,uint32_t allow_delete_file_nums_max)
    : file_index(folder_path, folder_config_size_B, allow_delete_file_nums_max, 128, 128, 32)
    {
    }

    file_index(const char *folder_path,uint32_t folder_config_size_B)
    : file_index(folder_path, folder_config_size_B, 10, 128, 128, 32)
    {
    }

    ~file_index()
    {
    }

    bool require_add_new_file(uint32_t file_size_B);
    bool add_new_file(const char *file_name);
    bool add_new_file(const char *file_name , long long time , int file_size);

    bool load_all_file_info(void);
    void print_all_file_info(void);
    
    // New test API
    uint32_t get_used_space() const { return folder_used_size_B; }
    uint32_t get_total_space() const { return folder_config_size_B; }
    uint32_t get_available_space() const { return folder_config_size_B - folder_used_size_B; }
    uint32_t get_max_delete_files() const { return allow_delete_file_nums_max; }
    const char* get_folder_path() const { return folder_path; }
    
    // Storage test APIs
    uint32_t get_file_count() const { return storage.get_count(); }
    bool is_storage_empty() const { return storage.is_storage_empty(); }
    uint32_t get_storage_unit_count() const { return storage.get_unit_count(); }
    bool is_storage_valid() const { return storage.is_valid(); }
    void file_index_sort(void) { this->storage.sort_all_files_by_timestamp(); }
};

