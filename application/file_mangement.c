#include "file_mangement.h"
#include "obboto_bsp_config.h"
#include "esp_log.h"
#include "esp_random.h"
#include "olog.h"
#include <dirent.h>
#include <string.h>
#include <sys/stat.h>
#include <stdio.h>

static const char *TAG = "file_management";

// Maximum supported file count
#define MAX_FILES_IN_FOLDER 1000

// File path buffer size
#define FILE_PATH_BUFFER_SIZE 256

/**
 * @brief Build the full file path
 */
static esp_err_t _build_full_path(const char *input_path, char *full_path, size_t full_path_size) {
    if (!input_path || !full_path || full_path_size == 0) {
        return ESP_FAIL;
    }

    if (strncmp(input_path, SDCARD_MOUNT_POINT, strlen(SDCARD_MOUNT_POINT)) == 0) {
        strncpy(full_path, input_path, full_path_size - 1);
    } else {
        snprintf(full_path, full_path_size, "%s%s%s", 
                SDCARD_MOUNT_POINT, 
                (input_path[0] == '/') ? "" : "/", 
                input_path);
    }
    full_path[full_path_size - 1] = '\0';
    return ESP_OK;
}

/**
 * @brief Check whether the entry is a regular file
 */
static bool _is_regular_file(const char *file_path) {
    struct stat file_stat;
    return (stat(file_path, &file_stat) == 0) && S_ISREG(file_stat.st_mode);
}

esp_err_t app_file_management_init(void) {
    OLOG_INFO("文件管理模块初始化完成");
    return ESP_OK;
}

bool app_file_management_folder_exists(const char *folder_path) {
    if (!folder_path) return false;

    char full_path[FILE_PATH_BUFFER_SIZE];
    if (_build_full_path(folder_path, full_path, sizeof(full_path)) != ESP_OK) {
        return false;
    }

    struct stat folder_stat;
    return (stat(full_path, &folder_stat) == 0) && S_ISDIR(folder_stat.st_mode);
}

int app_file_management_get_file_count(const char *folder_path) {
    if (!folder_path) return -1;

    char full_path[FILE_PATH_BUFFER_SIZE];
    if (_build_full_path(folder_path, full_path, sizeof(full_path)) != ESP_OK) {
        return -1;
    }
    
    // Check that the folder exists first
    struct stat folder_stat;
    if (stat(full_path, &folder_stat) != 0 || !S_ISDIR(folder_stat.st_mode)) {
        return -1;
    }

    DIR *dir = opendir(full_path);
    if (!dir) return -1;

    int file_count = 0;
    struct dirent *entry;
    char file_full_path[FILE_PATH_BUFFER_SIZE];

    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }

        snprintf(file_full_path, sizeof(file_full_path), "%s/%s", full_path, entry->d_name);
        if (_is_regular_file(file_full_path)) {
            file_count++;
        }
    }

    closedir(dir);
    return file_count;
}

char* app_file_management_get_random_file(const char *folder_path) {
    static char selected_file_path[FILE_PATH_BUFFER_SIZE];  // Store the result in a static buffer
    
    if (!folder_path) {
        OLOG_ERROR("参数无效：folder_path为NULL");
        return NULL;
    }

    char full_folder_path[FILE_PATH_BUFFER_SIZE];
    if (_build_full_path(folder_path, full_folder_path, sizeof(full_folder_path)) != ESP_OK) {
        OLOG_ERROR("构建完整路径失败: %s", folder_path);
        return NULL;
    }

    if (!app_file_management_folder_exists(folder_path)) {
        OLOG_ERROR("文件夹不存在: %s", folder_path ? folder_path : "NULL");
        return NULL;
    }


    int file_count = app_file_management_get_file_count(full_folder_path);
    if (file_count <= 0) {
        OLOG_WARN("文件夹中无文件: %s", folder_path);
        return NULL;
    }

    // Generate a random index
    uint32_t random_index = esp_random() % file_count;
    OLOG_INFO("从 %d 个文件中选择第 %d 个", file_count, (int)random_index);

    // Scan for the target file
    DIR *dir = opendir(full_folder_path);
    if (!dir) {
        OLOG_ERROR("无法打开目录: %s", full_folder_path);
        return NULL;
    }

    int current_index = 0;
    struct dirent *entry;
    char file_full_path[FILE_PATH_BUFFER_SIZE];

    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }

        snprintf(file_full_path, sizeof(file_full_path), "%s/%s", full_folder_path, entry->d_name);
        
        if (_is_regular_file(file_full_path)) {
            if (current_index == random_index) {
                strncpy(selected_file_path, file_full_path, sizeof(selected_file_path) - 1);
                selected_file_path[sizeof(selected_file_path) - 1] = '\0';
                closedir(dir);
                OLOG_INFO("选择文件: %s", selected_file_path);
                return selected_file_path;
            }
            current_index++;
        }
    }

    closedir(dir);
    OLOG_ERROR("未找到目标文件");
    return NULL;
}

//file manerager
//auto clear(log file , creation gif , custom gif and music)
//upload file sys status

size_t calculate_folder_size(const char *folder_path) {
    DIR *dir = opendir(folder_path);
    if (!dir) {
        OLOG_ERROR("Failed to open dir: %s", folder_path);
        return 0;
    }

    struct dirent *entry;
    struct stat st;
    char full_path[256];
    size_t total_size = 0;

    while ((entry = readdir(dir)) != NULL) {
        snprintf(full_path, sizeof(full_path), "%s/%s", folder_path, entry->d_name);

        // Skip . and ..
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;

        if (stat(full_path, &st) == 0) {
            if (S_ISREG(st.st_mode)) {
                total_size += st.st_size;
            }
            else if (S_ISDIR(st.st_mode)) {
                // total_size += calculate_folder_size(full_path);// Include this line if subdirectories are supported
                OLOG_ERROR("this folder has sub folder:%s",full_path);
            }
        }
    }

    closedir(dir);
    return total_size;
}

void file_delete_by_path(const char *path) {
    // Check whether the file exists
    FILE *f = fopen(path, "r");
    if (f != NULL) {
        fclose(f);
        remove(path);
        OLOG_WARN("File <%s> delete scuess", path);
    }else{
        OLOG_WARN("File <%s> is not existed", path);
    }
}

#include "ff.h"

int check_fatfs_space(const char *path) {
    FATFS *fs;
    DWORD free_clusters;
    FRESULT res = f_getfree(path, &free_clusters, &fs);
    if (res == FR_OK) {
        DWORD total_clusters = fs->n_fatent - 2;
        DWORD free_sectors = free_clusters * fs->csize;
        DWORD total_sectors = total_clusters * fs->csize;

        OLOG_INFO("总空间: %llu bytes\n", (uint64_t)total_sectors * 512);
        OLOG_INFO("可用空间: %llu bytes\n", (uint64_t)free_sectors * 512);
        return (uint64_t)free_sectors * 512;
    } else {
        OLOG_INFO("f_getfree failed: %d\n", res);
        return -1;
    }
}

void file_manerager_task(void *param) {
    int run_time_interval_min = 5;
    while (1) {
        //check sd available space
        int available_space = check_fatfs_space(SDCARD_MOUNT_POINT);
        float log_space_mb = calculate_folder_size(SDCARD_MOUNT_POINT"/logs")/1024.0/1024.0;
        float creation_space_mb = calculate_folder_size(SDCARD_MOUNT_POINT"/cartoon/creation")/1024.0/1024.0;
        OLOG_INFO("log folder size:%.2f M , creation folder size:%.2f M",log_space_mb,creation_space_mb);
        break;

        if(creation_space_mb > 100) {
            //Too many custom animations
        }

        if (log_space_mb > 10)
        {
            //Too many log files
        }
        

        vTaskDelay(run_time_interval_min * 60 * 1000);
    }
}

file_type_e file_management_get_file_type(const char* file_path) {
    if (!file_path) return file_type_unknow;
    
    const char *dot = strrchr(file_path, '.');
    if (!dot) return file_type_unknow;
    
    if (strcasecmp(dot, ".gif") == 0) return file_type_gif;
    if (strcasecmp(dot, ".png") == 0) return file_type_png;
    
    return file_type_unknow;
}

//file time tool
void file_update_timestamp_utc(const char *path) {
    struct tm now_tm;
    time_t now;
    time(&now);
    now_tm = *gmtime(&now);//UTC:0

    FILINFO fno;
    fno.fdate = ((now_tm.tm_year + 1900 - 1980) << 9) | ((now_tm.tm_mon + 1) << 5) | (now_tm.tm_mday);
    fno.ftime = (now_tm.tm_hour << 11) | (now_tm.tm_min << 5) | (now_tm.tm_sec / 2);

    if (strstr(path,"/sdcard") != NULL) { path += 7; }//This file API does not accept paths starting with /sdcard

    FRESULT res = f_utime(path, &fno);
    if (res == FR_OK) {
        printf("File time updated to: %04d-%02d-%02d %02d:%02d:%02d\n",
            now_tm.tm_year + 1900, now_tm.tm_mon + 1, now_tm.tm_mday,
            now_tm.tm_hour, now_tm.tm_min, now_tm.tm_sec);
    } else {
        printf("Failed to update time, error = %d\n", res);
    }
}

time_t file_get_timestamp_local(const char *path) {
    FILINFO fno;
    if (strstr(path,SDCARD_MOUNT_POINT) != NULL) { path += strlen(SDCARD_MOUNT_POINT); }//This file API does not accept paths starting with /sdcard
    f_stat(path, &fno);

    struct tm t;
    t.tm_year = ((fno.fdate >> 9) & 0x7F) + 1980 - 1900;
    t.tm_mon  = ((fno.fdate >> 5) & 0x0F) - 1;
    t.tm_mday = fno.fdate & 0x1F;

    t.tm_hour = (fno.ftime >> 11) & 0x1F;
    t.tm_min  = (fno.ftime >> 5) & 0x3F;
    t.tm_sec  = (fno.ftime & 0x1F) * 2;
    time_t ts = mktime(&t);
    return ts;
}

// Timestamp in seconds
time_t file_get_timestamp_utc(const char *path) {
    //calculate time offset
    time_t now = time(NULL);
    struct tm gm = *gmtime(&now);      // UTC
    struct tm loc = *localtime(&now);  // Local
    time_t offset = mktime(&loc) - mktime(&gm);//local - utc

    time_t ts = file_get_timestamp_local(path) + offset;
    return ts;
}