#include "file_index.h"
#include <cstring>
#include <cstdio>
#include <sys/stat.h>
#include <unistd.h>

#define LOG_INFO  printf
#define LOG_WARN  printf
#define LOG_ERROR printf
#define LOG_DEBUG printf

bool file_index::require_add_new_file(uint32_t file_size_B){
    if (this->have_idle_space(file_size_B)) {
        return true;
    }else{
        uint8_t deleted_file_num = 0;
        while (deleted_file_num++ < this->allow_delete_file_nums_max) {
            if(this->delete_oldest_file() == false) {
                LOG_ERROR("delete oldest file faild!\n");
            }
            if(this->have_idle_space(file_size_B)) {
                return true;
            }
        }
        return false;
    }
}

bool file_index::add_new_file(const char *file_name){
    char full_file_name[128] = {0};
    std::strncpy(full_file_name,file_name,sizeof(full_file_name) - 1);
    const char *index = std::strstr(full_file_name,this->folder_path);//file_name must have same father path
    if (index == full_file_name) {
        // Check whether the file exists first
        struct stat st = {0};
        if (stat(file_name, &st) != 0 || !S_ISREG(st.st_mode)) {
            LOG_ERROR("error file does not exist or is not a regular file: %s\n", file_name);
            return false;
        }
        
        index += std::strlen(this->folder_path)+1;
        if(this->storage.add_new_file(index) == true) {
            // Get the file size and update used space
            // uint32_t file_size = this->get_file_size(file_name);
            uint32_t file_size = st.st_size;
            this->folder_used_size_B += file_size;
            return true;
        }
        else return false;
    }else {
        LOG_ERROR("error unknown path: %s not found in %s\n", this->folder_path, file_name);
        return false;
    }
    
}

bool file_index::add_new_file(const char *file_name , long long time , int file_size){
    char full_file_name[128] = {0};
    std::strncpy(full_file_name,file_name,sizeof(full_file_name) - 1);
    const char *index = std::strstr(full_file_name,this->folder_path);//file_name must have same father path
    if (index == full_file_name) {
        index += std::strlen(this->folder_path)+1;
        if(this->storage.add_new_file(index,time) == true) {
            // Get the file size and update used space
            this->folder_used_size_B += file_size;
            return true;
        }
        else return false;
    }else {
        LOG_ERROR("error unknown path: %s not found in %s\n", this->folder_path, file_name);
        return false;
    }
    
}

bool file_index::load_all_file_info(void) {
    this->folder_used_size_B = this->storage.load_all_file_info(this->folder_path);
    LOG_INFO("folder size:%d B\n",this->folder_used_size_B);
    return this->folder_used_size_B == 0 ? true : false;
}

void file_index::print_all_file_info(void) {
    this->storage.print_all_file_info(this->folder_path);
}


//private method

bool file_index::have_idle_space(uint32_t file_size_B) {
    if (this->folder_used_size_B + file_size_B < this->folder_config_size_B) {
        return true;
    }else {
        return false;
    }
}

bool file_index::get_file_fullname(const char* file_name , char *full_file_name) {
    int result = std::snprintf(full_file_name, 256, "%s/%s", this->folder_path, file_name);
    return result > 0 && result < 256;
}

uint32_t file_index::get_file_size(const char *full_file_name) {
    struct stat st = {0};
    if (stat(full_file_name, &st) == 0 && S_ISREG(st.st_mode)) {
        return st.st_size;
    }else{
        LOG_ERROR("file is not existed");
        return 0;
    }
}

bool file_index::delete_oldest_file(void) {
    char file_name[128] = {0};
    char full_file_name[256] = {0};
    if (this->storage.peek_oldest_file(file_name) == true)
    {
        this->get_file_fullname(file_name,full_file_name);
        int size = this->get_file_size(full_file_name);
        if (unlink(full_file_name) == 0 && this->storage.pop_old_file(file_name) == true) {
            this->folder_used_size_B -= size;
            return true;
        }
    }
    LOG_ERROR("something wrong during deleted file\n");
    return false;
}