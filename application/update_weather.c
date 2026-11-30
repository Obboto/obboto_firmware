#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "esp_http_client.h"
#include "esp_tls.h"
#include "esp_crt_bundle.h"
#include "cJSON.h"
#include <string.h>
#include "esp_err.h"
#include "update_token.h"
#include "update_weather.h"
#include "olog.h"
#include "system_manage.h"

#define HTTP_RECV_BUFFER_SIZE 1024

static weather_info_t _weather_info;

const weather_info_t *get_weather_info(void) {
    return &_weather_info;
}

void print_weather_info(void) {
#define _PRINT(field) OLOG_INFO( #field ": %s", _weather_info.field)
    _PRINT(city);
    _PRINT(curr_temp);
    _PRINT(min_temp);
    _PRINT(max_temp);
    _PRINT(feels_like);
    _PRINT(humidity);
    _PRINT(weather);
#undef _PRINT
}

#define _UPDATE_FIELD(json, dest, default_value) ((json != NULL && cJSON_IsString(json)) ? \
                                                  strcpy(_weather_info.dest, cJSON_GetStringValue(json)) : \
                                                  strcpy(_weather_info.dest, default_value))
esp_err_t update_weather(void) {
    esp_http_client_config_t config = {
        .url = get_server_url(),
        .method = HTTP_METHOD_GET,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .buffer_size = HTTP_RECV_BUFFER_SIZE,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);

    esp_http_client_set_url(client, topic_2_url("obboto-base-server/v1/weather/query"));
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_header(client, "FIRMWARE-VERSION", get_fw_version());
    esp_http_client_set_header(client, "Authorization", get_token());

    esp_err_t err = esp_http_client_open(client, 0);
    if (err != ESP_OK) {
        esp_http_client_cleanup(client);
        OLOG_ERROR("Failed to open HTTP connection: %s", esp_err_to_name(err));
        return err;
    }
    int content_length = esp_http_client_fetch_headers(client);
    if (content_length < 0) {
        esp_http_client_cleanup(client);
        return err;
    }
    char output_buffer[HTTP_RECV_BUFFER_SIZE + 1] = {0};

    int read_len = esp_http_client_read_response(client, output_buffer, HTTP_RECV_BUFFER_SIZE);
    output_buffer[read_len] = '\0';
    if (read_len > 0) {
        // {"code":0,"msg":"SUCCESS","data":{"city":"Shenzhen","minTemp":"14.29","maxTemp":"17.86","temp":"15.29","feelsLike":"14.70","humidity":"70%","weather":"Clear"}}
        // OLOG_INFO("weather: %s", output_buffer);
        cJSON *j_root = cJSON_Parse(output_buffer);
        if (j_root != NULL) {
            // cJSON *j_code = cJSON_GetObjectItem(j_root, "code");
            // cJSON *j_msg = cJSON_GetObjectItem(j_root, "msg");
            cJSON *j_data = cJSON_GetObjectItem(j_root, "data");
            if (j_data != NULL) {
                cJSON *j_city = cJSON_GetObjectItem(j_data, "city");
                cJSON *j_temp = cJSON_GetObjectItem(j_data, "temp");
                cJSON *j_minTemp = cJSON_GetObjectItem(j_data, "minTemp");
                cJSON *j_maxTemp = cJSON_GetObjectItem(j_data, "maxTemp");
                cJSON *j_feelsLike = cJSON_GetObjectItem(j_data, "feelsLike");
                cJSON *j_humidity = cJSON_GetObjectItem(j_data, "humidity");
                cJSON *j_weather = cJSON_GetObjectItem(j_data, "weather");

                memset(&_weather_info, '\0', sizeof(_weather_info));

                _UPDATE_FIELD(j_city, city, "N/A");
                _UPDATE_FIELD(j_temp, curr_temp, "N/A");
                _UPDATE_FIELD(j_minTemp, min_temp, "N/A");
                _UPDATE_FIELD(j_maxTemp, max_temp, "N/A");
                _UPDATE_FIELD(j_feelsLike, feels_like, "N/A");
                _UPDATE_FIELD(j_humidity, humidity, "N/A");
                _UPDATE_FIELD(j_weather, weather, "N/A");
            }
        }
        cJSON_Delete(j_root);
    } else {
        OLOG_ERROR("Http client recv fail, %d", read_len);
    }

    esp_http_client_cleanup(client);
    return ESP_OK;
}
