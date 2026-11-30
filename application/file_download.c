#include <string.h>
#include <errno.h>
#include "esp_log.h"
#include "esp_netif.h"
#include "freertos/FreeRTOS.h"
#include "semaphore.h"
#include "esp_system.h"
#include "esp_tls.h"
#include "esp_http_client.h"
#include "cJSON.h"
#include "esp_bit_defs.h"
#include "update_token.h"
#include "file_download.h"
#include "obboto_bsp_config.h"
#include "hammer.h"
#include "cJSON.h"
#include "esp_heap_caps.h"
#include "olog.h"
#include "system_manage.h"
#include "logo_led.h"
#include "app_ui.h"
#include "submit_status.h"
#include "file_mangement.h"
#include "ff.h"

#define MD5_CHECK_FAIL_RETRY_MAX     3
#define DOWNLOAD_BUFFER_SIZE (1024 * 4)  // Buffer
#define DOWNLOAD_PROGRESS_INTERVAL_MS 1000  // Update progress once per second

static QueueHandle_t _download_queue = NULL;
static TaskHandle_t _task_handle = NULL;
static bool _downloading = false;


static bool verify_file_md5(const char* path, const uint8_t* expected_md5) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    
    md5_context_t md5_ctx;
    esp_rom_md5_init(&md5_ctx);
    
    uint8_t buffer[1024];
    size_t bytes_read;
    while ((bytes_read = fread(buffer, 1, sizeof(buffer), f)) > 0) {
        esp_rom_md5_update(&md5_ctx, buffer, bytes_read);
    }
    
    fclose(f);
    
    uint8_t actual_md5[16];
    esp_rom_md5_final(actual_md5, &md5_ctx);
    
    return (memcmp(expected_md5, actual_md5, 16) == 0);
}

// URL encoding helper
static char *url_encode_char(char c, char *buf) {
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
        *buf = c;
        return buf + 1;
    } else if (c == ' ') {
        *buf = '%';
        *(buf + 1) = '2';
        *(buf + 2) = '0';
        return buf + 3;
    } else {
        sprintf(buf, "%%%02X", (unsigned char)c);
        return buf + 3;
    }
}

static char *url_encode(const char *url, char *encoded_url, size_t buf_size) {
    char *p = encoded_url;
    while (*url && (size_t)(p - encoded_url) < buf_size - 4) {
        p = url_encode_char(*url, p);
        url++;
    }
    *p = '\0';
    return encoded_url;
}

int parse_schema_and_download(const char* schema_path) {
    FILE *fp = fopen(schema_path, "r");
    if (fp == NULL) {
        return;
    }
    logo_led_blink(COLOR_GREEN, 1000, 1000, -1, NULL); 
    long length = 0;
    fseek(fp, 0, SEEK_END);
    length = ftell(fp);
    fseek(fp, 0, SEEK_SET);

    if (length <= 0) {
        OLOG_ERROR("%s length error %d", schema_path, length);
        return -1;
    }
    char *json_buff = heap_caps_malloc(length + 1, MALLOC_CAP_SPIRAM);
    if (json_buff == NULL) {
        OLOG_ERROR("heap_caps_malloc error");
        return -2;
    }
    fread(json_buff, 1, length, fp);
    fclose(fp);
    remove(schema_path);//delete resource list file
    json_buff[length] = '\0';
    cJSON *j_root = cJSON_Parse(json_buff);
    int ret = -1;
    if (j_root != NULL && cJSON_IsArray(j_root) && cJSON_GetArraySize(j_root) > 0) {
        int total_files = cJSON_GetArraySize(j_root);
        int downloaded_files = 0;
        
        for (int i = 0; i < total_files; i++) {
            cJSON *j_data = cJSON_GetArrayItem(j_root, i);
            if (j_data != NULL) {
                cJSON *j_url = cJSON_GetObjectItem(j_data, "url");
                cJSON *j_md5 = cJSON_GetObjectItem(j_data, "signature");
                cJSON *j_path = cJSON_GetObjectItem(j_data, "path");
                cJSON *j_force = cJSON_GetObjectItem(j_data, "force");
                if (j_url != NULL && j_md5 != NULL && j_path != NULL && cJSON_IsString(j_url) && cJSON_IsString(j_md5) && cJSON_IsString(j_path)) {
                    const char *url = cJSON_GetStringValue(j_url);
                    const char *md5 = cJSON_GetStringValue(j_md5);
                    const char *path = cJSON_GetStringValue(j_path);
                    bool force = false;
                    if (j_force != NULL && cJSON_IsBool(j_force) && cJSON_IsTrue(j_force)) {
                        force = true;
                    }

                    uint8_t md5_hex[16] = {0};
                    hex_string_to_hex_data(md5, md5_hex);
                    
                    char path_buff[256];
                    if (strcmp(path, "/") == 0) {
                        snprintf(path_buff, sizeof(path_buff), "%s/%s", SDCARD_MOUNT_POINT, o_basename(url));
                    } else {
                        o_mkdir_p(path);
                        snprintf(path_buff, sizeof(path_buff), "%s%s/%s", SDCARD_MOUNT_POINT, path, o_basename(url));
                    }

                    char safe_path[256];
                    strncpy(safe_path, path_buff, sizeof(safe_path) - 1);
                    safe_path[sizeof(safe_path) - 1] = '\0';

                    // OLOG_WARN("[%d/%d] Request download %s to %s, md5 %s", i+1, total_files, url, safe_path, md5);
                    
                    file_download(url, safe_path, md5_hex, force);
                    downloaded_files++;
                } else {
                    OLOG_WARN("lack of info");
                }
            } else {
                OLOG_WARN("data is null");
            }
        }
        logo_led_on(COLOR_WHITE); 
        ret = (downloaded_files == total_files) ? 0 : -1;
    } else {
        OLOG_ERROR("cJSON_Parse error");
        logo_led_on(COLOR_WHITE);
    }
    if (j_root) cJSON_Delete(j_root);
    if (json_buff) free(json_buff);
    return ret;
}


esp_err_t get_schema_url(download_info_t ** schema_infos, int *schema_size) {
    const int buffer_size = 1024 * 4;
    char *output_buffer = heap_caps_malloc(buffer_size + 1, MALLOC_CAP_INTERNAL);
    static const char* topic = "iot-device-resources-server/v1/check";
    esp_http_client_config_t config = {
        .url = get_server_url(),
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);

    int content_length = 0;
    if (output_buffer == NULL) {
        OLOG_ERROR("heap_caps_malloc fail");
        return ESP_ERR_NO_MEM;
    }

    memset(output_buffer, '\0', sizeof(output_buffer));
    // generate json
    cJSON *post_data = cJSON_CreateObject();
    cJSON_AddStringToObject(post_data, "version", get_http_version());
    char *post_data_str = cJSON_PrintUnformatted(post_data);

    esp_http_client_set_url(client, topic_2_url(topic));
    esp_http_client_set_method(client, HTTP_METHOD_POST);
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_header(client, "FIRMWARE-VERSION", get_fw_version());
    esp_http_client_set_header(client, "Authorization", get_token());
    esp_err_t err = esp_http_client_open(client, strlen(post_data_str));

    if (err != ESP_OK) {
        OLOG_ERROR("Failed to open HTTP connection: %s", esp_err_to_name(err));
    } else {
        int wlen = esp_http_client_write(client, post_data_str, strlen(post_data_str));
        if (wlen < 0) {
            OLOG_ERROR("Http client write failed");
        }
        content_length = esp_http_client_fetch_headers(client);
        if (content_length < 0) {
            OLOG_ERROR("HTTP client fetch headers failed");
        } else {
            int data_read = esp_http_client_read_response(client, output_buffer, buffer_size);
            if (data_read > 0) {
                output_buffer[data_read] = '\0';
                OLOG_INFO("HTTP POST Status = %d, content_length = %"PRId64,
                esp_http_client_get_status_code(client),
                esp_http_client_get_content_length(client));
                err = ESP_ERR_NOT_FINISHED;


                // parse json
                cJSON *json = cJSON_Parse(output_buffer);
                // cJSON *json_code = cJSON_GetObjectItem(json, "code");
                cJSON *json_msg = cJSON_GetObjectItem(json, "msg");
                cJSON *json_datas = cJSON_GetObjectItem(json, "data");

                if (json_msg != NULL && json_datas != NULL && cJSON_IsString(json_msg)) {
                    const char *msg = cJSON_GetStringValue(json_msg);
                    if (strcmp("SUCCESS", msg) == 0 && cJSON_IsArray(json_datas)) {
                        int size_ = cJSON_GetArraySize(json_datas);
                        if (size_ > 0) {
                            download_info_t *infos = malloc(sizeof(download_info_t) * size_);
                            *schema_size = size_;
                            *schema_infos = infos;
                            for (int i = 0; i < size_ && infos != NULL; i++) {
                                cJSON *json_data = cJSON_GetArrayItem(json_datas, i);
                                if (json_data != NULL) {
                                    cJSON *json_url = cJSON_GetObjectItem(json_data, "url");
                                    cJSON *json_md5 = cJSON_GetObjectItem(json_data, "signature");
                                    cJSON *json_version = cJSON_GetObjectItem(json_data, "version");
                                    if (json_version != NULL && cJSON_IsString(json_version)) {
                                        const char *ver = cJSON_GetStringValue(json_version);
                                        strncpy(infos[i].version, ver, sizeof(infos[i].version) - 1);
                                        infos[i].version[sizeof(infos[i].version) - 1] = '\0';
                                        OLOG_INFO("Schema version: %s", infos[i].version);
                                    }
                                    if (json_url != NULL && json_md5 != NULL && cJSON_IsString(json_url) && cJSON_IsString(json_md5)) {
                                        const char *url = cJSON_GetStringValue(json_url);
                                        const char *md5 = cJSON_GetStringValue(json_md5);
                                        memset(infos[i].src_url, '\0', sizeof(infos[i].src_url));
                                        strcpy(infos[i].src_url, url);
                                        snprintf(infos[i].dest_path, sizeof(infos[i].dest_path), "%s/%s", SDCARD_MOUNT_POINT, o_basename(url));
                                        hex_string_to_hex_data(md5, infos[i].src_md5);
                                        infos[i].is_binary = false;
                                        infos[i].force = true;
                                        OLOG_WARN("Update Schema, %s to %s", infos[i].src_url, infos[i].dest_path);
                                        err = ESP_OK;
                                    }
                                }
                            }
                            if (err != ESP_OK) {
                                free(infos);
                                schema_infos = NULL;
                            }
                        }else if(size_ == 0){
                            err = ESP_OK;
                        }
                    }
                }
                cJSON_Delete(json);
            } else {
                OLOG_ERROR("Http client recv fail, %d", data_read);
            }
        }
    }

    cJSON_Delete(post_data);
    free(post_data_str);
    heap_caps_free(output_buffer);
    
    esp_http_client_close(client);
    esp_http_client_cleanup(client);

    return err;
}

void file_download_by_info(const download_info_t *info) {
    if (info != NULL) {
        xQueueSend(_download_queue, info, portMAX_DELAY);
    }
}

void file_download(const char* src_url, const char *dest_path, uint8_t src_md5[16], bool force) {
    download_info_t info;
    memset(&info, 0, sizeof(info));
    strcpy(info.src_url, src_url);
    strcpy(info.dest_path, dest_path);
    memcpy(info.src_md5, src_md5, sizeof(info.src_md5));
    info.is_binary = true;
    info.force = force;

    xQueueSend(_download_queue, &info, portMAX_DELAY);
}

typedef struct {
    int64_t total_bytes;
    int64_t last_time;
    float last_speed;
} download_progress_t;

static void update_download_progress(download_progress_t *progress, int bytes, int total_size) {
    int64_t current_time = esp_timer_get_time() / 1000;  
    progress->total_bytes += bytes;
    
    if ((current_time - progress->last_time) >= DOWNLOAD_PROGRESS_INTERVAL_MS) {
        
        float speed = (float)bytes * 1000 / 
                     (current_time - progress->last_time) / 1024;  
        progress->last_speed = speed;
        
        int progress_percent = (progress->total_bytes * 100) / total_size;
        OLOG_INFO("Downloading: %d%% (%.1f KB/s)", progress_percent, speed);
        progress->last_time = current_time;
    }
}

// Download event handler that calculates and displays the current transfer speed
static esp_err_t _download_event_handler(esp_http_client_event_t *evt)
{
    const char *TAG = "_download_event_handler";

    //TODO: Support resuming downloads
    static char file_temp_name [256+5] = {0};
    static FILE *file_fd = NULL;
    static download_info_t download_info = {0};

    // Download statistics
    static size_t total_downloaded = 0;
    static size_t last_downloaded = 0;
    static int64_t start_time = 0;
    static int64_t last_time = 0;

    switch(evt->event_id) {
        case HTTP_EVENT_ON_CONNECTED:
            // ESP_LOGI(TAG, "HTTP_EVENT_ON_CONNECTED");
            if(evt->user_data != NULL) download_info = *((download_info_t *)evt->user_data);
            snprintf(file_temp_name,256+5,"%s.tmp",download_info.dest_path);
            if(sd_file_exists(file_temp_name) == true) remove(file_temp_name);
            if (file_fd != NULL) { fclose(file_fd); file_fd = NULL;}
            file_fd =  fopen(file_temp_name, download_info.is_binary ? "wb" : "w");
            
            // Check that the file opened
            if (file_fd == NULL) {
                ESP_LOGE(TAG, "Failed to open file: %s", file_temp_name);
                return ESP_FAIL;
            }

            esp_rom_md5_init(&download_info.md5);

            total_downloaded = 0;
            last_downloaded = 0;
            start_time = esp_timer_get_time();
            last_time = start_time;
            break;
        case HTTP_EVENT_HEADER_SENT:
            ESP_LOGD(TAG, "HTTP_EVENT_HEADER_SENT");
            break;
        case HTTP_EVENT_ON_HEADER:
            if (strcasecmp(evt->header_key, "Content-Length") == 0) {
                // ESP_LOGI(TAG, "File size: %s bytes %d", evt->header_value,atoi(evt->header_value));
                if (strstr(download_info.dest_path,"/sdcard/cartoon/creation") != NULL) {
                    if (require_add_file(atoi(evt->header_value)) == false) {
                        OLOG_ERROR("negative to add file!");
                        esp_http_client_close(evt->client);  // Disconnect immediately
                        return ESP_FAIL;  // Return an error to abort perform()
                    }
                }
            }
            break;
        case HTTP_EVENT_ON_DATA:
            if (esp_http_client_is_chunked_response(evt->client) == false) {
                // If user_data buffer is configured, copy the response into the buffer
                if (evt->user_data) {
                    if (file_fd != NULL) {
                        if (fwrite(evt->data, 1, evt->data_len, file_fd) != evt->data_len) {}
                        esp_rom_md5_update(&download_info.md5, evt->data, evt->data_len);
                    }
                }
            }
            int64_t current_time = esp_timer_get_time();
            total_downloaded += evt->data_len;
            
            // Update the speed once per second
            // if (current_time - last_time >= 1000000) { // One second equals 1,000,000 microseconds
            //     double elapsed_seconds = (double)(current_time - start_time) / 1000000.0;
            //     double interval_seconds = (double)(current_time - last_time) / 1000000.0;
            //     size_t interval_downloaded = total_downloaded - last_downloaded;
            //     double current_speed = (double)interval_downloaded / interval_seconds;
            //     double average_speed = (double)total_downloaded / elapsed_seconds;
                
            //     ESP_LOGI(TAG, "Downloaded: %zu bytes (%.2f MB), current speed: %.2f KB/s, average speed: %.2f KB/s",
            //                 total_downloaded, (double)total_downloaded / (1024.0 * 1024.0),
            //                 current_speed / 1024.0, average_speed / 1024.0);
                
            //     last_downloaded = total_downloaded;
            //     last_time = current_time;
            // }
            break;
        case HTTP_EVENT_ON_FINISH:
            //verify md5
            //rename file
            if (file_fd != NULL) {
                fclose(file_fd); 
                file_fd = NULL;

            }

                uint8_t md5hex[16];
                esp_rom_md5_final(md5hex, &download_info.md5);
                if (memcmp(download_info.src_md5, md5hex, sizeof(download_info.src_md5)) != 0) {
                    OLOG_ERROR("MD5 check failed");
                    remove(file_temp_name);
                }else {
                    if(rename(file_temp_name,download_info.dest_path) == 0) {
                        OLOG_INFO("rename succ");
                        file_update_timestamp_utc(download_info.dest_path);
                        long long timestamp = file_get_timestamp_utc(download_info.dest_path);

                        OLOG_INFO("file timestamp is %lld",timestamp);
                        if (strstr(download_info.dest_path,"/sdcard/cartoon/creation") != NULL) {
                            if (add_new_file(download_info.dest_path,timestamp,total_downloaded) == false) {
                                OLOG_ERROR("add new file faild");
                            }
                        }else{
                            OLOG_ERROR("download path is not creation");
                        }
                    }
                }
            {
                int64_t end_time = esp_timer_get_time();
                double total_time = (double)(end_time - start_time) / 1000000.0;
                double final_speed = (double)total_downloaded / total_time;
                
                // ESP_LOGI(TAG, "Download complete!");
                // ESP_LOGI(TAG, "Total downloaded: %zu bytes (%.2f MB)", total_downloaded, (double)total_downloaded / (1024.0 * 1024.0));
                // ESP_LOGI(TAG, "Elapsed time: %.2f seconds", total_time);
                // ESP_LOGI(TAG, "Average speed: %.2f KB/s (%.2f MB/s)", final_speed / 1024.0, final_speed / (1024.0 * 1024.0));
            }
            memset(file_temp_name,0,sizeof(file_temp_name));
            memset(&download_info,0,sizeof(download_info_t));
            break;
        case HTTP_EVENT_DISCONNECTED:
            // ESP_LOGI(TAG, "HTTP_EVENT_DISCONNECTED");
            memset(file_temp_name,0,sizeof(file_temp_name));
            memset(&download_info,0,sizeof(download_info_t));
            if (file_fd != NULL) { fclose(file_fd); file_fd = NULL;}
            break;
        case HTTP_EVENT_ERROR:
            OLOG_ERROR("HTTP_EVENT_ERROR");
            // Close the file if an error occurs
            if (file_fd != NULL) { fclose(file_fd); file_fd = NULL; }
            memset(&download_info,0,sizeof(download_info_t));
            break;
        case HTTP_EVENT_REDIRECT:
            ESP_LOGD(TAG, "HTTP_EVENT_REDIRECT");
            esp_http_client_set_redirection(evt->client);
            break;
    }
    return ESP_OK;
}


static void _download_file_process(void) {
    while(1) {
        download_info_t info;
        if (xQueueReceive(_download_queue, &info, portMAX_DELAY) == pdTRUE) {
            _downloading = true;
            ui_clear_string();
            ui_show_string(40, 0, "LOADING", COLOR_WHITE, FONT_1206);
            ui_enable_string();
            logo_led_blink(COLOR_GREEN, 1000, 1000, -1, NULL);
            ui_flush();

            if (info.singal_download_flag == true && strlen(info.src_url) == 0) {//get resource url when url is null
                if (get_resource_paths(&info) == ESP_OK && strlen(info.src_url) != 0) {//now only use for get resource url make sure info include dest_path
                    OLOG_INFO("get resource path succ");
                }else{
                    OLOG_ERROR("get src url faild");
                    submit_file_task_status(info.singal_download_id, 2);
                    goto CLEAR;
                }
            }

            // Check whether the file exists
            if(sd_file_exists(info.dest_path) == true) {
                if (info.force == true) {
                    OLOG_WARN("File force download <%s> has existed, delete", info.dest_path);
                    remove(info.dest_path);
                }else {
                    goto CLEAR;
                }
            }

            int fail_cnt = 0;
            bool download_success = false;

            while (fail_cnt++ < MD5_CHECK_FAIL_RETRY_MAX && !download_success) {
                // Encode the URL
                char encoded_url[512];  // Increase the buffer size
                char *p = encoded_url;
                const char *src = info.src_url;
                
                // Rewrite the scheme to HTTP if the original URL starts with HTTPS
                // if (strncmp(src, "https://", 8) == 0) {
                    memcpy(encoded_url, "http://", 7);
                    p = encoded_url + 7;
                    src += 8;  // Skip the original https:// prefix
                // }
                
                while (*src && (p - encoded_url) < sizeof(encoded_url) - 4) {
                    if (isalnum(*src) || *src == '-' || *src == '_' || *src == '.' || *src == '/' || *src == ':') {
                        *p++ = *src;
                    } else if (*src == ' ') {
                        *p++ = '%';
                        *p++ = '2';
                        *p++ = '0';
                    } else {
                        sprintf(p, "%%%02X", (unsigned char)*src);
                        p += 3;
                    }
                    src++;
                }
                *p = '\0';

                // OLOG_INFO("Encoded URL: %s", encoded_url);

                esp_http_client_config_t config = {
                    .url = encoded_url,
                    .method = HTTP_METHOD_GET,
                    .buffer_size = DOWNLOAD_BUFFER_SIZE,
                    // .crt_bundle_attach = esp_crt_bundle_attach,

                    .event_handler = _download_event_handler,
                    .user_data = &info,
                    .timeout_ms = 30000,  // Timeout of 30 seconds
                    .keep_alive_enable = true,
                    // .transport_type = HTTP_TRANSPORT_OVER_SSL,
                };

                esp_http_client_handle_t client = esp_http_client_init(&config);
                esp_err_t err = esp_http_client_open(client, 0);
                if (err != ESP_OK) {
                    OLOG_ERROR("Failed to open HTTP connection: %s", esp_err_to_name(err));
                    // fclose(f);
                    esp_http_client_cleanup(client);
                    goto CLEAR;
                }

                err = esp_http_client_perform(client);
                const char *TAG = "_download_file_process";
                if (err == ESP_OK) {
                    int status_code = esp_http_client_get_status_code(client);
                    int64_t content_length = esp_http_client_get_content_length(client);
                    
                    // ESP_LOGI(TAG, "HTTP status code: %d", status_code);
                    if (content_length > 0) {
                        // ESP_LOGI(TAG, "File size: %lld bytes (%.2f MB)", content_length, (double)content_length / (1024.0 * 1024.0));
                    }
                    
                    if (status_code == 200) {
                        download_success = true;
                        // ESP_LOGI(TAG, "File download complete!");
                        if (info.singal_download_flag == true) {
                            submit_file_task_status(info.singal_download_id, 1);
                        }
                    } else {
                        ESP_LOGE(TAG, "下载失败，HTTP状态码: %d", status_code);
                        if (info.singal_download_flag == true) {submit_file_task_status(info.singal_download_id, 2);}
                    }
                } else {
                    ESP_LOGE(TAG, "HTTP请求失败: %s", esp_err_to_name(err));
                    if (info.singal_download_flag == true) {submit_file_task_status(info.singal_download_id, 2);}
                }


                esp_http_client_cleanup(client);

            }
            
            _downloading = false;
        }
CLEAR:
        if (uxQueueMessagesWaiting(_download_queue) == 0) {//there is no more file need to be download exit download mode now
            logo_led_on(COLOR_WHITE);
            ui_clear_string();
            ui_clear();
        }
        if (info.singal_download_show == true) {
            file_type_e file_type = file_management_get_file_type(info.dest_path);
            switch (file_type) {
                case file_type_gif:
                    ui_show_gif_with_time(info.dest_path, true, CLEAR_AFTER_SHOW);
                    break;
                case file_type_png:
                    ui_show_png(info.dest_path);
                    break;
                default:
                    break;
            }
        }
    }
    vTaskDelete(NULL);
}

void file_download_init(void) {
    _download_queue = xQueueCreate(2, sizeof(download_info_t)); 
    xTaskCreatePinnedToCore(&_download_file_process, "http_task", 1024 * 10, NULL, 10, &_task_handle, 0);
}


esp_err_t send_download_status(int download_status)
{
    char messageId[33];
    snprintf(messageId, sizeof(messageId), "%08" PRIx32 "%08" PRIx32, esp_random(), esp_random());
    
    cJSON *data = cJSON_CreateObject();
    cJSON_AddStringToObject(data, "messageId", messageId);
    cJSON_AddStringToObject(data, "method", "reported");
    cJSON_AddStringToObject(data, "eventIdentifier", "download");  // Event ID
    cJSON_AddStringToObject(data, "module", "default");            // Module ID
    
    cJSON *output = cJSON_AddObjectToObject(data, "output");       // Output object
    cJSON_AddNumberToObject(output, "status", download_status);    // Status value

    char *data_str = cJSON_PrintUnformatted(data);
    int msg_id = mqtt_publish("thing/event/up", data_str);
    
    // Use the same log structure as PIR events
    ESP_LOGI("DOWNLOAD", "%s", data_str);  // Reuse the JSON already generated
    
    // Free resources in the same order as PIR events
    cJSON_Delete(data);
    free(data_str);
    
    return (msg_id >= 0) ? ESP_OK : ESP_FAIL;
}

bool is_downloading(void) {
    return _downloading || (uxQueueMessagesWaiting(_download_queue) > 0);
}

/**
 * @brief Check whether a file exists on the SD card
 * 
 * @param file_path File path, with or without the SDCARD_MOUNT_POINT prefix
 * @return true if the file exists
 * @return false if the file is missing or inaccessible
 */
bool sd_file_exists(const char* file_path)
{
    char full_path[256] = {0};

    int write_len = strlen(file_path) > sizeof(full_path)-1 ? sizeof(full_path) -1 : strlen(file_path); 
    
    // Check whether the path already has the SD card mount prefix
    if (strncmp(file_path, SDCARD_MOUNT_POINT, strlen(SDCARD_MOUNT_POINT)) == 0) {
        strncpy(full_path, file_path, write_len);
    } else {
        // Add the SD card mount prefix
        snprintf(full_path, sizeof(full_path), "%s/%s", SDCARD_MOUNT_POINT, file_path);
    }
    full_path[sizeof(full_path) - 1] = '\0';
    
    // Try opening the file to check whether it exists
    FILE *f = fopen(full_path, "r");
    if (f != NULL) {
        fclose(f);
        return true;
    }
    
    return false;
}

/**
 * @brief Run the resource download workflow
 * 
 * This function handles the entire resource download workflow.
 * 1. Get the latest resource schema metadata.
 * 2. Download all schema files.
 * 3. Parse each schema and download the resources it defines.
 * 4. Update the resource version.
 * 5. Report the device status.
 * 
 * @return ESP_OK on success or ESP_FAIL on failure
 */
esp_err_t download_resources(void)
{
    esp_err_t ret = ESP_FAIL;
    ESP_LOGE("DOWNLOAD", "download_resources");
    net_submit_device_status(get_http_version(), STATUS_INSTALLING, NULL, NULL);
    
    download_info_t *schema_s = NULL;
    int size = 0;
    do{
        if ((ret = get_schema_url(&schema_s, &size)) == ESP_OK) {
            if(schema_s != NULL) {
                OLOG_INFO("get_schema_url succ, size %d", size);
                
                for (int i = 0; i < size; i++) {
                    // OLOG_INFO("file_download %s", schema_s[i].dest_path);
                    file_download_by_info(&schema_s[i]);
                    while (is_downloading()) {
                        vTaskDelay(pdMS_TO_TICKS(10));
                    }
                    OLOG_INFO("parse_schema_and_download %s", schema_s[i].dest_path);
                    parse_schema_and_download(schema_s[i].dest_path);
                }
                
                // Save the last schema version before freeing resources
                if (size > 0 && schema_s[size-1].version[0] != '\0') {
                    ESP_LOGE("VERSION", "Saving last resource version: %s", schema_s[size-1].version);
                    set_http_version(schema_s[size-1].version);
                }
                
                free(schema_s);
            }else {
                OLOG_INFO("get_schema_url succ but size is 0");
            }
        } else {
            OLOG_ERROR("get_schema_url fail");
        }
    }while (size == 8);
    OLOG_INFO("=== download resource finish ===");
    
    net_submit_device_status(get_http_version(), STATUS_INSTALL_SUCCESS, NULL, NULL);
    ui_clear();
    return ret;
}

/**
 * @brief Download a single resource
 * 
 * Download one resource to the given SD card path, with optional MD5 verification
 * 
 * @param sd_path Destination on the SD card, relative to SDCARD_MOUNT_POINT or absolute (the resolved path must start with /sdcard)
 * @param resource_url Resource download URL
 * @param md5_str Expected MD5 checksum
 * @param id Identifier from the MQTT message
 * @return ESP_OK if the download succeeds or ESP_FAIL if it fails
 */
esp_err_t download_single_resource(const char* sd_path, const char* resource_url, const char* md5_str, const char* id, bool show_after_download)
{
    if (sd_path == NULL) {
        OLOG_ERROR("Invalid parameters: sd_path or resource_url is NULL");
        return ESP_FAIL;
    }

    // Check whether the download queue has been initialized
    if (_download_queue == NULL) {
        OLOG_ERROR("Download queue not initialized");
        return ESP_FAIL;
    }
    
    { // Extract the parent directory and create it
        char dir_path[256] = {0};
        const char *p = sd_path;
        if((p = strstr(sd_path,SDCARD_MOUNT_POINT)) == NULL) {
            p = sd_path;
        }else{
            p = sd_path+strlen(SDCARD_MOUNT_POINT);
        }
        strncpy(dir_path,p,sizeof(dir_path)-1);
        char *last_slash = strrchr(dir_path, '/');
        if (last_slash != NULL) {
            *last_slash = 0;
        }
        o_mkdir_p(dir_path);
    }
    
    // Process the MD5 checksum
    uint8_t md5_bytes[16] = {0};
    // bool has_md5 = false;
    
    if (md5_str != NULL && strlen(md5_str) > 0) {
        hex_string_to_hex_data(md5_str, md5_bytes);
        // has_md5 = true;
        OLOG_INFO("Using MD5 verification: %s", md5_str);
    } else {
        OLOG_WARN("No MD5 provided, download will proceed without verification");
    }
    
    OLOG_INFO("开始下载: %s -> %s", resource_url == NULL ? "NULL" : resource_url, sd_path);

    download_info_t info = {0};
    if(resource_url != NULL) strncpy(info.src_url,resource_url,sizeof(info.src_url)-1);
    strncpy(info.dest_path, sd_path,sizeof(info.dest_path)-1);
    if(md5_bytes != NULL) memcpy(info.src_md5, md5_bytes, sizeof(info.src_md5));
    if(id != NULL) memcpy(info.singal_download_id, id, sizeof(info.singal_download_id));
    info.is_binary = true;
    info.force = true;
    info.singal_download_flag = 1;
    info.singal_download_show = show_after_download;

    if(xQueueSend(_download_queue, &info, 1 * 1000) == pdTRUE) {
        return ESP_OK;
    }else {
        submit_file_task_status(id, 2);
        return ESP_FAIL;
    }
}

//background download
static void background_download_task(void *param) {
    const int free_time_start = 2;
    const int free_time_end   = 4;
    int run_time_interval_min = 5;
    typedef enum {
        execute_pend = 0,
        execute_run,
        execute_done,
        execute_fail
    }execute_status;
    execute_status background_download_status = execute_pend;
    time_t last_update_time = 0;
    int retry_times = 0;
    while (1) {
        time_t now;
        struct tm timeinfo;
        time(&now);
        localtime_r(&now, &timeinfo);
        if (background_download_status == execute_pend || background_download_status == execute_fail) {
            if (free_time_start <= timeinfo.tm_hour && timeinfo.tm_hour < free_time_end) {
                if (is_in_scene() == false && is_showing_gif() == false) {
                    background_download_status = execute_run;
                    if (download_resources() == ESP_OK) {
                        last_update_time = now;
                        background_download_status = execute_done;
                        run_time_interval_min = 20;
                        retry_times = 0;
                    }else {
                        background_download_status = execute_fail;
                        run_time_interval_min = 2 * ++retry_times;
                    }
                    
                }
            }
        }
        if(difftime(now, last_update_time) >= 24 * 3600){
            background_download_status = execute_pend;
            run_time_interval_min = 5;
            retry_times = 0;
        }
        vTaskDelay(pdMS_TO_TICKS(run_time_interval_min * 60 * 1000));
    }
}

void file_background_download_init(void) {
    xTaskCreate(background_download_task, "bg_download_task", 1024 * 4, NULL, 18, NULL);
}