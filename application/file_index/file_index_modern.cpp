#if 0

#include "file_index_modern.h"
#include <filesystem>
#include <iostream>

namespace fs = std::filesystem;

bool file_index_modern::require_add_new_file(uint32_t file_size_B) {
    if (this->have_idle_space(file_size_B)) {
        return true;
    } else {
        uint8_t delete_file_num = 0;
        while (delete_file_num++ < this->allow_delete_file_nums_max) {
            this->delete_oldest_file();
            if (this->have_idle_space(file_size_B)) {
                return true;
            }
        }
        return false;
    }
}

bool file_index_modern::add_new_file(const std::string& file_name) {
    try {
        fs::path file_path(file_name);
        fs::path folder_path_obj(this->folder_path);
        
        // Check whether the file is inside the specified folder
        auto relative_path = fs::relative(file_path, folder_path_obj);
        if (relative_path.string().find("..") != std::string::npos) {
            std::cerr << "Error: File is not under the specified folder path" << std::endl;
            return false;
        }
        
        return this->storage.add_new_file(relative_path.string().c_str());
    } catch (const fs::filesystem_error& ex) {
        std::cerr << "Filesystem error: " << ex.what() << std::endl;
        return false;
    }
}

// Private methods

bool file_index_modern::have_idle_space(uint32_t file_size_B) const {
    return (this->folder_used_size_B + file_size_B) < this->folder_config_size_B;
}

std::string file_index_modern::get_file_fullname(const std::string& file_name) const {
    fs::path full_path = fs::path(this->folder_path) / file_name;
    return full_path.string();
}

uint32_t file_index_modern::get_file_size(const std::string& file_name) const {
    try {
        fs::path file_path(file_name);
        if (fs::exists(file_path) && fs::is_regular_file(file_path)) {
            return static_cast<uint32_t>(fs::file_size(file_path));
        }
    } catch (const fs::filesystem_error& ex) {
        std::cerr << "Error getting file size: " << ex.what() << std::endl;
    }
    return 0;
}

bool file_index_modern::delete_oldest_file() {
    char file_name[128] = {0};
    if (this->storage.peek_oldest_file(file_name)) {
        try {
            std::string full_file_name = this->get_file_fullname(file_name);
            uint32_t size = this->get_file_size(full_file_name);
            
            if (fs::remove(full_file_name) && this->storage.pop_old_file(file_name)) {
                this->folder_used_size_B -= size;
                return true;
            }
        } catch (const fs::filesystem_error& ex) {
            std::cerr << "Error deleting file: " << ex.what() << std::endl;
        }
    }
    return false;
}

#endif