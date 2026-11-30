// Startup function
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "ff.h"

#include "olog.h"
#include "file_index_interface.h"


static file_index_handle_t file_index_handle = NULL;

static void index_build_task(void *param) {
    FF_DIR dir;
    FILINFO fno;
    assert(param != NULL);
    const char *folder_name = (char *)param;
    
    file_index_handle = file_index_create(folder_name, 1024*1024*50, 50, 200, 64, 32);//10K, allow 50 deletions, 20 groups of 10 each
    assert(file_index_handle != NULL);

    int64_t start_time = esp_timer_get_time();
    char fullpath[256];

    int nums = 0;

    //calculate time offset
    time_t now = time(NULL);
    struct tm gm = *gmtime(&now);      // UTC
    struct tm loc = *localtime(&now);  // Local
    time_t offset = mktime(&loc) -  mktime(&gm);//local - utc

    FRESULT result = f_opendir(&dir,folder_name+8);//Strip the leading sdcard path component
    if (result == FR_OK) {

        while ((result = f_readdir(&dir,&fno)) == FR_OK && fno.fname != NULL && fno.fname[0] != 0) {
            snprintf(fullpath, sizeof(fullpath)-1, "%s/%s", folder_name, fno.fname);
            if(strstr(fno.fname,".tmp") != NULL) { unlink(fullpath); continue;}
            if (!file_index_require_add_new_file(file_index_handle, fno.fsize)) {
                OLOG_ERROR("在%s文件时空间不足", fno.fname);
                break;
            }
            
            struct tm t;
            t.tm_year = ((fno.fdate >> 9) & 0x7F) + 1980 - 1900;
            t.tm_mon  = ((fno.fdate >> 5) & 0x0F) - 1;
            t.tm_mday = fno.fdate & 0x1F;

            t.tm_hour = (fno.ftime >> 11) & 0x1F;
            t.tm_min  = (fno.ftime >> 5) & 0x3F;
            t.tm_sec  = (fno.ftime & 0x1F) * 2;

            time_t ts = mktime(&t) + offset;          // Timestamp in seconds
            
            if (!file_index_add_new_file_info(file_index_handle, fullpath , ts , fno.fsize)) {
                OLOG_ERROR("在%s文件时添加失败", fno.fname);
                break;
            }
            nums++;
        }
        f_closedir(&dir);
    }

    int64_t add_time = esp_timer_get_time() - start_time;
    OLOG_INFO("添加%d个文件耗时: %lld微秒, 平均每个: %.2f微秒",  nums, add_time, (double)add_time / nums);

    start_time = esp_timer_get_time();
    file_index_sort(file_index_handle);
    add_time = esp_timer_get_time() - start_time;
    OLOG_INFO("排序%d个文件耗时: %lld微秒, 平均每个: %.2f微秒", nums, add_time, (double)add_time / nums);

    vTaskDelete(NULL);
}

void start_build_file_index(const char *folder_path) {
    static TaskHandle_t indexTaskHandle = NULL;
    xTaskCreate(index_build_task, "IndexBuildTask", 8*1024, (void *)folder_path, 10, &indexTaskHandle);
    vTaskDelay(pdMS_TO_TICKS(100));
    while (eTaskGetState(indexTaskHandle) != eDeleted) {//Run synchronously to prevent heavy SD card access during indexing from disrupting later file operations
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    indexTaskHandle = NULL;
    OLOG_INFO("index build completed");
}

void print_file_index_list(void) {
    file_index_print_all_file_info(file_index_handle);
}

//Temporary interface
bool require_add_file(uint32_t file_size_B) {
    if (file_index_require_add_new_file(file_index_handle, file_size_B) == false) {
        return false;
    }else {
        return true;
    }
}

bool add_new_file(const char *full_file_name, long long time, int file_size) {
    if (file_index_add_new_file_info(file_index_handle, full_file_name , time , file_size) == false) {
        return false;
    }else {
        return true;
    }
}