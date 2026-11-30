#include "app_ota.h"
#include <string.h>
#include <inttypes.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "freertos/event_groups.h"
#include "esp_system.h"
#include "esp_event.h"
#include "esp_ota_ops.h"
#include "esp_http_client.h"
#include "esp_https_ota.h"
#include "esp_crt_bundle.h"
#include "app_ui.h"
#include "update_token.h"
#include "cJSON.h"
#include "logo_led.h"
#include "olog.h"
#include "system_manage.h"
#include "app_scene.h"

#define HTTP_RECV_BUFFER_SIZE   512

static char fw_url_buffer[256];
static bool _is_in_ota = false;
static TaskHandle_t _task_handle = NULL;
static SemaphoreHandle_t _ota_sem;

static void ota_start_callback(void);
static void ota_in_process_callback(int process);
static void ota_fail_callback(void);
static void ota_success_callback(void);

const char* get_fw_version(void) {
    static esp_app_desc_t *info_p = NULL;
    static esp_app_desc_t info = {
        .version = "unknow",
    };
    if (info_p == NULL) {
        const esp_partition_t *running = esp_ota_get_running_partition();
        int retry = 3;
        esp_err_t res = ESP_FAIL;
        do {
            res = esp_ota_get_partition_description(running, &info);
        } while(res != ESP_OK && retry-- < 3);
        if (res == ESP_OK) {
            info_p = &info;
        }
    }
    return info_p->version;
}

static void event_handler(void* arg, esp_event_base_t event_base,
                          int32_t event_id, void* event_data)
{
    if (event_base == ESP_HTTPS_OTA_EVENT) {
        switch (event_id) {
            case ESP_HTTPS_OTA_START:
                OLOG_INFO("OTA started");
                break;
            case ESP_HTTPS_OTA_CONNECTED:
                OLOG_INFO("Connected to server");
                break;
            case ESP_HTTPS_OTA_GET_IMG_DESC:
                OLOG_INFO("Reading Image Description");
                break;
            case ESP_HTTPS_OTA_VERIFY_CHIP_ID:
                OLOG_INFO("Verifying chip id of new image: %d", *(esp_chip_id_t *)event_data);
                break;
            case ESP_HTTPS_OTA_DECRYPT_CB:
                OLOG_INFO("Callback to decrypt function");
                break;
            case ESP_HTTPS_OTA_WRITE_FLASH:
                OLOG_INFO("Writing to flash: %d written", *(int *)event_data);
                break;
            case ESP_HTTPS_OTA_UPDATE_BOOT_PARTITION:
                OLOG_INFO("Boot partition updated. Next Partition: %d", *(esp_partition_subtype_t *)event_data);
                break;
            case ESP_HTTPS_OTA_FINISH:
                OLOG_INFO("OTA finish");
                break;
            case ESP_HTTPS_OTA_ABORT:
                OLOG_INFO("OTA abort");
                break;
        }
    }
}

static esp_err_t validate_image_header(esp_app_desc_t *new_app_info)
{
    if (new_app_info == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    return ESP_OK;
}

static esp_err_t _http_client_init_cb(esp_http_client_handle_t http_client)
{
    return ESP_OK;
}

static void _ota_process(void) {
    esp_https_ota_handle_t https_ota_handle = NULL;

    esp_err_t ota_finish_err = ESP_OK;
    esp_http_client_config_t config = {
        .url = fw_url_buffer,
        .timeout_ms = 6000,
        .keep_alive_enable = true,
        .buffer_size = 1024 * 50,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };

    esp_https_ota_config_t ota_config = {
        .http_config = &config,
        .http_client_init_cb = _http_client_init_cb, 
        .buffer_caps = MALLOC_CAP_SPIRAM,
        .max_http_request_size = 1024 * 50,
    };

    int start_ota_time = time(NULL);
    ota_start_callback();
    esp_err_t err = esp_https_ota_begin(&ota_config, &https_ota_handle);
    if (err != ESP_OK) {
        OLOG_ERROR("ESP HTTPS OTA Begin failed");
        esp_https_ota_abort(https_ota_handle);
        ota_fail_callback();
    }
    
    esp_app_desc_t app_desc;
    err = esp_https_ota_get_img_desc(https_ota_handle, &app_desc);
    if (err != ESP_OK) {
        OLOG_ERROR("esp_https_ota_get_img_desc failed");
        goto ota_end;
    }

    err = validate_image_header(&app_desc);
    if (err != ESP_OK) {
        OLOG_ERROR("image header verification failed");
        goto ota_end;
    }

    int total_size = esp_https_ota_get_image_size(https_ota_handle);
    int last_progress = 0;  // Track the last reported progress
    
    while (1) {
        err = esp_https_ota_perform(https_ota_handle);
        if (err != ESP_ERR_HTTPS_OTA_IN_PROGRESS) {
            break;
        }
        
        int len = esp_https_ota_get_image_len_read(https_ota_handle);
        int progress = (len * 100) / total_size;
        if (progress != last_progress) {
            last_progress = progress;
            ota_in_process_callback(progress);
        }
    }

    if (esp_https_ota_is_complete_data_received(https_ota_handle) != true) {
        // the OTA image was not completely received and user can customise the response to this situation.
        OLOG_ERROR("Complete data was not received.");
    } else {
        ota_finish_err = esp_https_ota_finish(https_ota_handle);
        if ((err == ESP_OK) && (ota_finish_err == ESP_OK)) {
            OLOG_INFO("ESP_HTTPS_OTA upgrade successful(%lds). Rebooting ...", (uint32_t)(time(NULL) - start_ota_time));
            ota_success_callback();
        } else {
            if (ota_finish_err == ESP_ERR_OTA_VALIDATE_FAILED) {
                OLOG_ERROR("Image validation failed, image is corrupted");
            }
            OLOG_ERROR("ESP_HTTPS_OTA upgrade failed 0x%x", ota_finish_err);
            ota_fail_callback();
        }
    }

ota_end:
    exit_sys_scene(scene_ota);
    
    esp_https_ota_abort(https_ota_handle);
    OLOG_ERROR("ESP_HTTPS_OTA upgrade failed");
    ota_fail_callback();
    vTaskDelay(60 * 1000);
    esp_restart();
}

static void _ota_task(void)
{
    while (1) {
        if (xSemaphoreTake(_ota_sem, portMAX_DELAY) == pdTRUE) {
            _ota_process();
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

bool is_has_new_firmware(const char out_fw_url[256]) {
    bool has_new = false;
    esp_http_client_config_t config = {
        .url = get_server_url(),
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    int content_length = 0;
    char output_buffer[HTTP_RECV_BUFFER_SIZE + 1] = {0};

    // generate json
    cJSON *post_data = cJSON_CreateObject();
    cJSON_AddStringToObject(post_data, "version", get_http_version());
    char *post_data_str = cJSON_PrintUnformatted(post_data);

    esp_http_client_set_url(client, topic_2_url("device-firmware-server/v1/check"));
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
        memset(output_buffer, '\0', sizeof(output_buffer));
        if (content_length < 0) {
            OLOG_ERROR("HTTP client fetch headers failed");
        } else {
            int data_read = esp_http_client_read_response(client, output_buffer, HTTP_RECV_BUFFER_SIZE);
            if (data_read > 0) {
                output_buffer[data_read] = '\0';
                OLOG_INFO("HTTP POST Status = %d, content_length = %"PRId64,
                esp_http_client_get_status_code(client),
                esp_http_client_get_content_length(client));
                // OLOG_INFO("Http client recv: %s", output_buffer);

                // parse json
                cJSON *json = cJSON_Parse(output_buffer);
                // cJSON *json_code = cJSON_GetObjectItem(json, "code");
                cJSON *json_msg = cJSON_GetObjectItem(json, "msg");
                cJSON *json_data = cJSON_GetObjectItem(json, "data");

                if (json_msg != NULL && cJSON_IsString(json_msg)) {
                    const char *msg = cJSON_GetStringValue(json_msg);
                    if ((strcmp("SUCCESS", msg) == 0) && json_data != NULL) {
                        cJSON *json_url = cJSON_GetObjectItem(json_data, "url");
                        cJSON *json_ver = cJSON_GetObjectItem(json_data,"version");
                        if (json_ver != NULL && json_url != NULL && cJSON_IsString(json_ver) && cJSON_IsString(json_url)) {
                            const char *url = cJSON_GetStringValue(json_url);
                            const char *version = cJSON_GetStringValue(json_ver);
                            OLOG_WARN("Found new firmware: %s", version);
                            if (strlen(url) > 5 && strcmp(version, get_fw_version()) != 0) {
                                memset(out_fw_url, '\0', sizeof(out_fw_url));
                                strcpy(out_fw_url, url);
                                has_new = true;
                            }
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
    return has_new;
}

static void ota_start_callback(void) {
    OLOG_WARN("ota_start_callback");
    _is_in_ota = true;
    ui_disable_gif();
    vTaskDelay(pdMS_TO_TICKS(50));
    ui_clear_string();
    ui_show_string(42, 0, "OTA0%", COLOR_WHITE, FONT_1206);
    ui_enable_string();
    ui_flush();
    logo_led_blink(COLOR_GREEN, 500, 500, -1, NULL);
}

static void ota_in_process_callback(int process) {
    // not delay in here
    OLOG_WARN("ota_in_process_callback %d%%", process);
    char buffer[10];
    snprintf(buffer, sizeof(buffer), "OTA%d%%", process);
    ui_clear_screen_buffer();
    ui_clear_string();
    ui_show_string(42, 0, buffer, COLOR_WHITE, FONT_1206);
    ui_enable_string();
    ui_flush();
}

static void ota_fail_callback(void) {
    OLOG_WARN("ota_fail_callback");
    ui_clear_screen_buffer();
    ui_clear_string();
    ui_show_string(42, 0, "OTA FAIL", COLOR_RED, FONT_1206);
    ui_enable_string();
    ui_flush();
    logo_led_on(COLOR_RED);
    _is_in_ota = false;
}

static void ota_success_callback(void) {
    OLOG_WARN("ota_success_callback");
    ui_clear_screen_buffer();
    ui_clear_string();
    ui_show_string(42, 0, "OTA SUCC", COLOR_GREEN, FONT_1206);
    ui_enable_string();
    ui_flush();
    logo_led_on(COLOR_GREEN);
    _is_in_ota = false;

    esp_restart();
    abort();
}

bool is_in_ota(void) {
    return _is_in_ota;
}

bool app_ota_start(const char fw_url[256]) {
    ui_clear();
    set_in_scene(scene_ota);
    app_music_stop();
    vTaskDelay(pdMS_TO_TICKS(200));

    ui_show_weather_close();
    ui_show_time_close();
    
    app_music_deinit();
    // app_ui_deinit();// Calling ui_deinit here prevents UI refresh

    vTaskDelay(pdMS_TO_TICKS(500));
    if (_task_handle == NULL && _ota_sem == NULL) {
        app_ota_init();
    }
    memset(fw_url_buffer, '\0', sizeof(fw_url_buffer));
    strcpy(fw_url_buffer, fw_url);
    _is_in_ota = true;
    
    if (xSemaphoreGive(_ota_sem) == pdPASS) {
        return true;
    }
    return false;
}

void app_ota_init(void) {
    _ota_sem = xSemaphoreCreateBinary();
    if (xTaskCreatePinnedToCore(&_ota_task, "ota", 1024 * 8, NULL, configMAX_PRIORITIES - 2, &_task_handle, 0) != pdPASS) {
        OLOG_ERROR("app_ota_init fail");
    }
}

void boot_form_factory(void){
    const esp_partition_t *factory = esp_partition_find_first(
        ESP_PARTITION_TYPE_APP,
        ESP_PARTITION_SUBTYPE_APP_FACTORY,
        NULL);

    if (factory) {
        esp_ota_set_boot_partition(factory);
        esp_restart();
    }
}

void boot_form_ota0(void){
    const esp_partition_t *ota_0 = esp_partition_find_first(
        ESP_PARTITION_TYPE_APP,
        ESP_PARTITION_SUBTYPE_APP_OTA_0,
        NULL);

    if (ota_0) {
        esp_ota_set_boot_partition(ota_0);
        esp_restart();
    }
}