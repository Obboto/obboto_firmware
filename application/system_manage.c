#include "esp_system.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include <string.h>
#include "obboto_bsp_config.h"
#include "sdcard.h"
#include "system_manage.h"
#include <time.h>
#include <stdbool.h>
#include "es8388.h"
#include "qma6100p.h"
#include "olog.h"
#include "cJSON.h"
#include "esp_log.h"

#define DEFAULT_SYS_TIME_MS     1735660800000   // 2025-01-01

static SemaphoreHandle_t _nvs_sem;
static device_info_t _device_info = {'\0'};
static char _deviceMqttUrl[64];
static char _deviceServerUrl[64];
static uint32_t _deviceMqttPort = 1883;

// DEVICE_INFO
// -- (old)device_info <device_info_t>
// -- factory_config <char N>
// USER_DATA
// -- token <char 256>
// -- token_timestamp <time_t>
// -- factory_reset <uint32>
// -- brightness <uint8>
static esp_err_t get_device_info_real(void) {
    esp_err_t res = ESP_FAIL;
    if (xSemaphoreTake(_nvs_sem, pdMS_TO_TICKS(1000)) == pdTRUE) {
        nvs_handle_t nvs;
        memset(&_device_info, 0, sizeof(_device_info));
        res = nvs_open("DEVICE_INFO", NVS_READONLY, &nvs);
        if (res == ESP_OK) {
            size_t len = sizeof(_device_info);
            res = nvs_get_blob(nvs, "device_info", &_device_info, &len);
            nvs_close(nvs);
        }
        xSemaphoreGive(_nvs_sem);
    }
    return res;
}

const device_info_t* get_device_info(void) {
    return &_device_info;
}

const char* get_device_mqtt_url(void) {
    return _deviceMqttUrl;
}

uint32_t get_device_mqtt_port(void) {
    return _deviceMqttPort;
}

const char* get_server_url(void) {
    return _deviceServerUrl;
}

// The factory configuration is provisioned separately in NVS.
// }
esp_err_t parse_factory_config(void) {
    esp_err_t res = ESP_FAIL;
    char buffer[1024] = {0};
    if (xSemaphoreTake(_nvs_sem, pdMS_TO_TICKS(1000)) == pdTRUE) {
        nvs_handle_t nvs;
        res = nvs_open("DEVICE_INFO", NVS_READONLY, &nvs);
        if (res == ESP_OK) {
            size_t len = sizeof(buffer) - 1;
            res = nvs_get_blob(nvs, "factory_config", buffer, &len);
            nvs_close(nvs);
        }
        xSemaphoreGive(_nvs_sem);
    }

    if (res == ESP_OK) {
        cJSON *j_root = cJSON_Parse(buffer);
        res = ESP_FAIL;
        if (j_root != NULL) {
            cJSON *j_productId = cJSON_GetObjectItem(j_root, "productId");
            cJSON *j_deviceId = cJSON_GetObjectItem(j_root, "deviceId");
            cJSON *j_sn = cJSON_GetObjectItem(j_root, "sn");
            cJSON *j_auth = cJSON_GetObjectItem(j_root, "auth");
            cJSON *j_extend = cJSON_GetObjectItem(j_root, "extend");
            if (j_productId != NULL && j_deviceId != NULL && j_auth != NULL && j_sn != NULL && \
                cJSON_IsString(j_productId) && \
                cJSON_IsString(j_sn) && \
                cJSON_IsString(j_deviceId)) {

                cJSON *j_secret = cJSON_GetObjectItem(j_auth, "secret");
                if (j_secret != NULL && cJSON_IsString(j_secret)) {
                    const char *productId = cJSON_GetStringValue(j_productId);
                    const char *deviceId = cJSON_GetStringValue(j_deviceId);
                    const char *sn = cJSON_GetStringValue(j_sn);
                    const char *secret = cJSON_GetStringValue(j_secret);

                    memset(&_device_info, '\0', sizeof(_device_info));
                    strncpy(_device_info.product_id, productId, strlen(productId));
                    strncpy(_device_info.device_id, deviceId, strlen(deviceId));
                    strncpy(_device_info.aes_secret, secret, strlen(secret));
                    strncpy(_device_info.sn, sn, strlen(sn));
                    res = ESP_OK;
                }
            }
            if (res == ESP_OK && j_extend != NULL) {
                cJSON *j_domain = cJSON_GetObjectItem(j_extend, "domain");
                if (j_domain != NULL) {
                    cJSON *j_deviceMqttUrl = cJSON_GetObjectItem(j_domain, "deviceMqttUrl");
                    cJSON *j_deviceServerUrl = cJSON_GetObjectItem(j_domain, "deviceServerUrl");
                    if (j_deviceMqttUrl != NULL && j_deviceServerUrl != NULL && \
                        cJSON_IsString(j_deviceMqttUrl) && \
                        cJSON_IsString(j_deviceServerUrl)) {
                        const char *deviceMqttUrl = cJSON_GetStringValue(j_deviceMqttUrl);
                        const char *deviceServerUrl = cJSON_GetStringValue(j_deviceServerUrl);
                        
                        memset(_deviceServerUrl, '\0', sizeof(_deviceServerUrl));
                        strncpy(_deviceServerUrl, deviceServerUrl, strlen(deviceServerUrl));

                        const char *url = strstr(deviceMqttUrl, "mqtt://");
                        if (url != NULL) {
                            url += strlen("mqtt://");
                            char *port = strchr(url, ':');
                            if (port != NULL) {
                                _deviceMqttPort = atoi(port + 1);
                                *port = '\0';
                            }
                            memset(_deviceMqttUrl, '\0', sizeof(_deviceMqttUrl));
                            strncpy(_deviceMqttUrl, url, strlen(url));
                        }
                    }
                }
            }
        }
    }
    return res;
}

esp_err_t set_factory_config(char *config_buff, uint32_t config_len) {
    esp_err_t res = ESP_FAIL;
    if (xSemaphoreTake(_nvs_sem, pdMS_TO_TICKS(1000)) == pdTRUE) {
        nvs_handle nvs;
        nvs_open("DEVICE_INFO", NVS_READWRITE, &nvs);
        int retry = 3;
        do {
            res = nvs_set_blob(nvs, "factory_config", config_buff, config_len);
            OLOG_INFO("set_factory_config (%d), 0x%x", retry, res);
        } while(res != ESP_OK && (retry-- > 0));
        res = nvs_commit(nvs);
        nvs_close(nvs);
        xSemaphoreGive(_nvs_sem);
    }
    return res;
}

esp_err_t get_user_data_by_key(const char *key, void *out, uint32_t *out_len) {
    esp_err_t res = ESP_FAIL;
    if (xSemaphoreTake(_nvs_sem, pdMS_TO_TICKS(1000)) == pdTRUE) {
        nvs_handle nvs;
        nvs_open("USER_DATA", NVS_READONLY, &nvs);
        int retry = 3;
        do {
            res = nvs_get_blob(nvs, key, out, out_len);
            OLOG_INFO("get_user_data_by_key (%d), %s, 0x%x", retry, key, res);
        } while(res != ESP_OK && (retry-- > 0));
        nvs_close(nvs);
        xSemaphoreGive(_nvs_sem);
    }
    return res;
}

esp_err_t set_user_data_by_key(const char *key, void *in, uint32_t in_len) {
    esp_err_t res = ESP_FAIL;
    if (xSemaphoreTake(_nvs_sem, pdMS_TO_TICKS(1000)) == pdTRUE) {
        nvs_handle nvs;
        nvs_open("USER_DATA", NVS_READWRITE, &nvs);
        int retry = 3;
        do {
            res = nvs_set_blob(nvs, key, in, in_len);
            ESP_LOGI("system_manage", "set_user_data_by_key (%d), %s, 0x%x", retry, key, res);
        } while(res != ESP_OK && (retry-- > 0));
        res = nvs_commit(nvs);
        nvs_close(nvs);
        xSemaphoreGive(_nvs_sem);
    }
    return res;
}


void set_system_time(time_t timestamp_ms, const char *timezone) {
    if (timestamp_ms == 0 || timezone == NULL) {
        return;
    }
    
    // Timezone handling
    char TimeZone[32] = {0}; int j = 0;
    for (int i = 0; j < sizeof(TimeZone)-1 && timezone[i] != 0; i++) {
        if (timezone[i] != ' ') {
            if (timezone[i] == '+' || timezone[i] == '-') {
                 TimeZone[j++] = timezone[i] == '+' ? '-' : '+';
            }else{
                TimeZone[j++] = timezone[i];
            }
        }
        
    }    

    setenv("TZ", TimeZone, 1);
    tzset();
    
    // Set the system time
    if (timestamp_ms >= DEFAULT_SYS_TIME_MS) {
        struct timeval tv;
        tv.tv_sec = timestamp_ms / 1000;
        tv.tv_usec = (timestamp_ms % 1000) * 1000;
        
        settimeofday(&tv, NULL);
    }
    OLOG_INFO("设置系统时间：%lld，时区：%s", (long long)timestamp_ms, TimeZone);   
}

int system_init(int factory_version) {
    olog_init();
    _nvs_sem = xSemaphoreCreateMutex();
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        if (nvs_flash_erase() != ESP_OK) {
            OLOG_ERROR("nvs_flash_erase fail");
            return -1;
        }
        ret = nvs_flash_init();
    }
    OLOG_INFO("\nnvs_flash init succ");

    if (parse_factory_config() != ESP_OK) {
        OLOG_WARN("Use old config...");
        get_device_info_real();
    }

    // update time
    // setenv("TZ", "CST-8", 1);
    // tzset();
    set_system_time(DEFAULT_SYS_TIME_MS, "UTC -08:00");

    if (ws2812_init(factory_version) != ESP_OK) {
        return -2;
    }
    OLOG_INFO("\nws2812 init succ");
    if (sdcard_init() != ESP_OK) {
        return -3;
    }
    OLOG_INFO("\nsdcard init succ");
    log_file_init();
    if (qma6100p_init() != ESP_OK) {
        return -4;
    }
    OLOG_INFO("\nqma6100p init succ");
    if (es8388_duplex_mode_init() != ESP_OK) {
        return -5;
    }
    OLOG_INFO("\nes8388 init succ");
    if (ntc_init() != ESP_OK) {
        return -6;
    }
    OLOG_INFO("\nntc init succ");
    
    return 0;
}

static bool is_online = false;

void system_enter_offline(void) {
    is_online = false;
    OLOG_WARN("system_enter_offline");
}

void system_enter_online(void) {
    is_online = true;
    OLOG_INFO("system_enter_online");
}

bool is_system_online(void) {
    return is_online;
}

time_t get_system_time_ms(void) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (time_t)((tv.tv_sec * 1000) + (tv.tv_usec / 1000));
}

/**
 * @brief Check whether the configured server is the US server
 * 
 * @return true for the US server, false for the China server
 */
