#pragma once
#include "esp_err.h"

#include "esp_crt_bundle.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char src_url[256];
    char dest_path[256];
    uint8_t src_md5[16];
    md5_context_t md5;
    bool is_binary;
    bool force;
    char version[32];
    //data for singal download
    uint8_t singal_download_flag;
    char singal_download_id[32];
    bool singal_download_show;
} download_info_t;


void file_download_init(void);
void file_background_download_init(void);
void file_download(const char* src_url, const char *dest_path, uint8_t src_md5[16], bool force);
void file_download_by_info(const download_info_t *info);
esp_err_t get_schema_url(download_info_t ** schema_infos, int *size);
int parse_schema_and_download(const char* schema_path);
esp_err_t send_download_status(int download_status);
bool is_downloading(void);
bool sd_file_exists(const char* file_path);
esp_err_t download_resources(void);
esp_err_t download_single_resource(const char* sd_path, const char* resource_url, const char* md5_str, const char* id, bool show_after_download);


#ifdef __cplusplus
}
#endif