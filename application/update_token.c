#include "mbedtls/aes.h"
#include "mbedtls/base64.h"
#include <string.h>
#include <time.h>
#include "esp_system.h"
#include "esp_tls.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_rom_md5.h"
#include "system_manage.h"
#include "cJSON.h"
#include "update_token.h"
#include "olog.h"
#include "esp_log.h"

#define HTTP_RECV_BUFFER_SIZE 512

static char _token_buffer[256];
static TimerHandle_t _token_timer = NULL;

static esp_err_t encrypt_data(const char *key, const char *input, size_t insize, char *output, size_t outsize) {
    const int AES_KEY_SIZE = 32;
    const int AES_BLOCK_SIZE = 16;

    if (strlen(key) != AES_KEY_SIZE || insize % AES_BLOCK_SIZE != 0) {
        OLOG_ERROR("encrypt_data error %d, %d", strlen(key), insize);
        return ESP_FAIL;
    }  
  
    unsigned char tmp[512] = {0};
    mbedtls_aes_context aes_ctx;
    mbedtls_aes_init(&aes_ctx);

    mbedtls_aes_setkey_enc(&aes_ctx, (uint8_t *)key, AES_KEY_SIZE * 8);

    for (size_t i = 0; i < insize; i += AES_BLOCK_SIZE) {
        mbedtls_aes_crypt_ecb(&aes_ctx, MBEDTLS_AES_ENCRYPT, (uint8_t *)&input[i], (uint8_t *)&tmp[i]);
    }

    mbedtls_aes_free(&aes_ctx);

    mbedtls_base64_encode((uint8_t *)output, outsize, &outsize, (uint8_t *)tmp, insize);

    return ESP_OK;
}

const char* topic_2_url(const char *topic) {
    static char buffer[256];
    memset(buffer, '\0', sizeof(buffer));
    snprintf(buffer, sizeof(buffer), "%s/iot-platform/%s", get_server_url(), topic);

    return buffer;
}

const char *get_token(void) {
    return _token_buffer;
}

static char _http_version[20];
const char *get_http_version(void) {
    int len;
    if (get_user_data_by_key("http_version", _http_version, &len) != ESP_OK) {
        memset(_http_version, '\0', sizeof(_http_version));
        strcpy(_http_version, "1");
        set_user_data_by_key("http_version", _http_version, sizeof(_http_version));
    }
    return _http_version;
}

void set_http_version(const char *ver) {
    memset(_http_version, '\0', sizeof(_http_version));
    strcpy(_http_version, ver);
    set_user_data_by_key("http_version", _http_version, sizeof(_http_version));
    OLOG_INFO("set http version: %s", _http_version);
}

esp_err_t update_token(void) {
    const device_info_t *device_info = get_device_info();
    if (get_server_url()[0] == '\0' || strlen(device_info->aes_secret) != 32) {
        return ESP_ERR_INVALID_STATE;
    }
    const char* topic = "iot-device-auth-server/v1/login";
    esp_http_client_config_t config = {
        .url = get_server_url(),
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL) {
        return ESP_FAIL;
    }

    char *output_buffer = malloc(HTTP_RECV_BUFFER_SIZE + 1);
    if (output_buffer == NULL) {
        OLOG_ERROR("Failed to allocate memory for output_buffer");
        esp_http_client_cleanup(client);
        return ESP_ERR_NO_MEM;
    }
    memset(output_buffer, 0, HTTP_RECV_BUFFER_SIZE + 1);
    int content_length = 0;
    esp_err_t err;


    char password[256] = {0};
    char tmp[64+16] = {0};
    snprintf(tmp, sizeof(tmp), "%s|%ld", device_info->device_id, (uint32_t)time(NULL));
    err = encrypt_data(device_info->aes_secret, tmp, sizeof(tmp), password, sizeof(password));
    if (err != ESP_OK) {
        OLOG_ERROR("Could not prepare device authentication");
        //Memory leak
        free(output_buffer);
        return err;
    }
    
    // generate json
    cJSON *post_data = cJSON_CreateObject();
    cJSON_AddStringToObject(post_data, "productId", device_info->product_id);
    cJSON_AddStringToObject(post_data, "deviceId", device_info->device_id);
    cJSON_AddStringToObject(post_data, "password", password);

    char *post_data_str = cJSON_PrintUnformatted(post_data);

    memset(output_buffer, '\0', sizeof(output_buffer));
    esp_http_client_set_url(client, topic_2_url(topic));
    esp_http_client_set_method(client, HTTP_METHOD_POST);
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_header(client, "FIRMWARE-VERSION", get_fw_version());
    err = esp_http_client_open(client, strlen(post_data_str));

    if (err != ESP_OK) {
        err = ESP_FAIL;
        OLOG_ERROR("Failed to open HTTP connection: %s", esp_err_to_name(err));
        cJSON_Delete(post_data);
        free(post_data_str);
        free(output_buffer);
        esp_http_client_cleanup(client);
        return err;
    } else {
        int wlen = esp_http_client_write(client, post_data_str, strlen(post_data_str));
        if (wlen < 0) {
            err = ESP_FAIL;
            OLOG_ERROR("Http client write failed");
            cJSON_Delete(post_data);
            free(post_data_str);
            free(output_buffer);
            esp_http_client_close(client);
            esp_http_client_cleanup(client);
            return err;
        }
        content_length = esp_http_client_fetch_headers(client);
        if (content_length < 0) {
            err = ESP_FAIL;
            OLOG_ERROR("HTTP client fetch headers failed");
            cJSON_Delete(post_data);
            free(post_data_str);
            free(output_buffer);
            esp_http_client_close(client);
            esp_http_client_cleanup(client);
            return err;
        } else {
            int data_read = esp_http_client_read_response(client, output_buffer, HTTP_RECV_BUFFER_SIZE);
            if (data_read > 0) {
                output_buffer[data_read] = '\0';
                
                // Existing processing logic
                OLOG_INFO("HTTP POST Status = %d, content_length = %"PRId64,
                esp_http_client_get_status_code(client),
                esp_http_client_get_content_length(client));

                // parse json
                cJSON *json = cJSON_Parse(output_buffer);
                // cJSON *json_code = cJSON_GetObjectItem(json, "code");
                cJSON *json_msg = cJSON_GetObjectItem(json, "msg");
                cJSON *json_data = cJSON_GetObjectItem(json, "data");

                if (json_msg != NULL && json_data != NULL && cJSON_IsString(json_msg)) {
                    const char *msg = cJSON_GetStringValue(json_msg);
                    if (strcmp("SUCCESS", msg) == 0) {
                        time_t timestamp = 0;
                        char timeZone[64] = {0};
                        cJSON *json_timestamp = cJSON_GetObjectItem(json_data,"timestamp");
                        cJSON *json_timeZone = cJSON_GetObjectItem(json_data,"timeZone");
                        if(json_timestamp != NULL && cJSON_IsNumber(json_timestamp)) {
                            timestamp = (time_t)json_timestamp->valuedouble;
                            
                            // Get the timezone offset
                            cJSON *json_offset = cJSON_GetObjectItem(json_data, "offset");
                            if (json_offset != NULL && cJSON_IsString(json_offset)) {
                                const char *offset = json_offset->valuestring;
                                // Pass the timestamp and timezone offset
                                set_system_time(timestamp, offset);
                                // OLOG_INFO("Set system time: %lld, timezone: %s", (long long)timestamp, offset);
                            }
                        }
                        cJSON *json_token = cJSON_GetObjectItem(json_data, "token");
                        if (json_token != NULL && cJSON_IsString(json_token)) {
                            const char *token = cJSON_GetStringValue(json_token);
                            if (token != NULL && token[0] && strlen(token) < sizeof(_token_buffer)) {
                                memset(_token_buffer, '\0', sizeof(_token_buffer));
                                memcpy(_token_buffer, token, strlen(token));
                                set_user_data_by_key("token", _token_buffer, sizeof(_token_buffer));
                                set_user_data_by_key("token_timestamp", &timestamp, sizeof(timestamp));
                            }
                        }
                    }
                }
                cJSON_Delete(json);
            } else {
                err = ESP_FAIL;
                OLOG_ERROR("Http client recv fail, %d", data_read);
                cJSON_Delete(post_data);
                free(post_data_str);
                free(output_buffer);
                esp_http_client_close(client);
                esp_http_client_cleanup(client);
                return err;
            }
        }
    }
    
    cJSON_Delete(post_data);
    free(post_data_str);
    free(output_buffer);
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    return err;
}

static void _an_hour_timer_cb(TimerHandle_t xTimer) {
    static uint32_t count = 0;
    if (++count == (3 * 24)) {  // 3 days
        count = 0;
        esp_err_t result;
        do {
            result = update_token();
        } while (result != ESP_OK && result != ESP_ERR_INVALID_STATE);
    }
}

void creat_token_timer(void) {
    if (_token_timer == NULL) {
        _token_timer = xTimerCreate("token", pdMS_TO_TICKS(3600 * 1000),pdTRUE, NULL, _an_hour_timer_cb);
        xTimerStart(_token_timer, 0);
    }
}

