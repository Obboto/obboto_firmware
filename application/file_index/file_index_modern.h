#if 0

#pragma once

#include "file_index_storage.h"
#include <string>
#include <filesystem>
#include <cstdint>

class file_index_modern
{
private:
    std::string folder_path;
    const uint32_t folder_config_size_B;
    uint32_t folder_used_size_B = 0;
    const uint8_t allow_delete_file_nums_max;

    file_index_storage storage;

    uint32_t get_file_size(const std::string& file_name) const;
    bool delete_oldest_file();

    bool have_idle_space(uint32_t file_size_B) const;
    std::string get_file_fullname(const std::string& file_name) const;
    
public:
    file_index_modern() = delete;

    file_index_modern(const std::string& folder_path, uint32_t folder_config_size_B, uint32_t allow_delete_file_nums_max,
                     uint8_t p_group_capacity, uint8_t file_name_max, uint8_t unit_capacity)
    : folder_path(folder_path),
      folder_config_size_B(folder_config_size_B),
      allow_delete_file_nums_max(allow_delete_file_nums_max),
      storage(p_group_capacity, file_name_max, unit_capacity)
    {
        // Ensure the path ends with a separator
        if (!folder_path.empty() && folder_path.back() != std::filesystem::path::preferred_separator) {
            this->folder_path += std::filesystem::path::preferred_separator;
        }
    }

    file_index_modern(const std::string& folder_path, uint32_t folder_config_size_B, uint32_t allow_delete_file_nums_max)
    : file_index_modern(folder_path, folder_config_size_B, allow_delete_file_nums_max, 128, 128, 32)
    {
    }

    file_index_modern(const std::string& folder_path, uint32_t folder_config_size_B)
    : file_index_modern(folder_path, folder_config_size_B, 10, 128, 128, 32)
    {
    }

    ~file_index_modern() = default;

    bool require_add_new_file(uint32_t file_size_B);
    bool add_new_file(const std::string& file_name);
};

#endif