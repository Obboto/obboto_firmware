#include "submit_status.h"

#include <stdio.h>
#include <string.h>
#include "cJSON.h"
#include "esp_log.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"

#include "freertos/semphr.h"

#include "olog.h"
#include "system_manage.h"
#include "update_token.h"
#include "file_mangement.h"
#include "obbo_mqtt_interface.h"

#include "app_timer.h"

#define HTTP_RECV_BUFFER_SIZE 512
#define TAG "SUBMIT_STATUS"

static esp_err_t _get_presigned_url(const char *file_name , char **presigned_url_buffer);
static esp_err_t _upload_log_file(const char *file_path , char *presigned_url_buffer);

typedef enum{
    SUBMIT_DEVICE_STATUS = 0,
    UPLOAD_DEVICE_INFO,
    GET_PRESIGNED_URL,
    UPLOAD_LOG_FILE,

    NET_METHODS_MAX,
}net_methods_t;

typedef struct
{
    net_methods_t request_method;
    void *param_1;
    void *param_2;
    void *param_3;
    void *param_4;

    uint8_t retry_times;
    uint8_t backoff_time;

    struct net_methods_node_t *next;
}net_methods_node_t;

static SemaphoreHandle_t _net_node_mutex = NULL;

static net_methods_node_t _net_node_head = {0};

static void _net_node_add(net_methods_node_t *node){
    // Check whether the semaphore has been initialized
    if (_net_node_mutex == NULL) {//Prevent a crash from uploading logs while offline
        ESP_LOGE(TAG, "_net_node_mutex not initialized, call net_dispatch_init() first");
        // Free the node to avoid a memory leak
        if (node->param_1) free(node->param_1);
        if (node->param_2) free(node->param_2);
        if (node->param_3) free(node->param_3);
        if (node->param_4) free(node->param_4);
        free(node);
        return;
    }
    
    if (xSemaphoreTake(_net_node_mutex, pdMS_TO_TICKS(1000)) == pdTRUE) {
        net_methods_node_t *node_p = &_net_node_head;
        while (node_p->next)
        {
            node_p = node_p->next;
        }
        node_p->next = node;
        node->next = NULL;
        xSemaphoreGive(_net_node_mutex);
    }
}

//only _net_request_schedule task call this function
static void _net_node_delete(net_methods_node_t *self){
    if(self == NULL) return;
    net_methods_node_t *prv = &_net_node_head;
    net_methods_node_t *node = _net_node_head.next;
    while (node)
    {
        if (node == self)
        {
            prv->next = node->next;
            switch (node->request_method)
            {
            case SUBMIT_DEVICE_STATUS:
                if (node->param_1) free(node->param_1);
                if (node->param_3) free(node->param_3);
                if (node->param_4) free(node->param_4);
                break;
            case UPLOAD_DEVICE_INFO:
                if (node->param_1) free(node->param_1);
                if (node->param_3) cJSON_Delete(node->param_3);
                break;
            case GET_PRESIGNED_URL:
                if (node->param_1) free(node->param_1);
                if (node->param_2) free(node->param_2);
                break;
            case UPLOAD_LOG_FILE:
                if (node->param_1) free(node->param_1);
                if (node->param_2) free(node->param_2);
                break;
            default:
                break;
            }
            free(node);
            return;
        }
        prv = node;
        node = node->next;     
    }
}

static void _net_request_schedule(void *param){
    const uint8_t backoff_list[10] = {3,3,3,3,3,6,12,24,48,96};
    while (1)
    {
        if (is_net_connected()){
            if (xSemaphoreTake(_net_node_mutex, pdMS_TO_TICKS(portMAX_DELAY)) == pdTRUE) {
                net_methods_node_t *current = _net_node_head.next;
                net_methods_node_t *next;

                while (current != NULL)
                {
                    next = current->next;
                    esp_err_t result = ESP_FAIL;

                    if (++(current->backoff_time) > backoff_list[current->retry_times]) {
                        current->retry_times++;
                        current->backoff_time = 0;

                        switch (current->request_method) {
                            case SUBMIT_DEVICE_STATUS:
                                result = submit_device_status((char *)current->param_1,
                                                            (int)(intptr_t)current->param_2,
                                                            (char *)current->param_3,
                                                            (char *)current->param_4);
                                break;
                            case UPLOAD_DEVICE_INFO:
                                result = upload_device_info((char *)current->param_1,
                                                            (bool)(intptr_t)current->param_2,
                                                            (cJSON *)current->param_3);
                                break;
                            case GET_PRESIGNED_URL:
                                if (_get_presigned_url((char *)current->param_1, (char **)&current->param_2) == ESP_OK)
                                {
                                    current->request_method = UPLOAD_LOG_FILE;
                                    current->retry_times = 0;
                                }
                                break;
                            case UPLOAD_LOG_FILE:
                                result = _upload_log_file((char *)current->param_1 , (char *)current->param_2);
                                break;
                            default:
                                break;
                        }
                    }

                    if (result == ESP_OK || current->retry_times > 10) {
                        _net_node_delete(current); // The current node has already been freed
                    }

                    current = next;
                }
                xSemaphoreGive(_net_node_mutex);
                vTaskDelay(pdMS_TO_TICKS(1000));
            }
        }else{
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }
}

void net_dispatch_init(void)
{
    _net_node_mutex = xSemaphoreCreateMutex();
    xTaskCreate(_net_request_schedule, "net_dispatch_task", 8*1024, NULL, 5, NULL);
}

void net_submit_device_status(const char *version, int status, const char *error_code, const char *describe) {
    if (status == 5) {
        if (xSemaphoreTake(_net_node_mutex, pdMS_TO_TICKS(1000)) == pdTRUE) {
            net_methods_node_t *prev = &_net_node_head;
            net_methods_node_t *curr = _net_node_head.next;

            while (curr != NULL) {
                net_methods_node_t *next = curr->next;

                if (curr->request_method == SUBMIT_DEVICE_STATUS &&
                    (int)(intptr_t)curr->param_2 == 4) {

                    prev->next = next;  // unlink
                    _net_node_delete(curr);  // free
                    // Leave prev unchanged because curr was freed
                } else {
                    prev = curr;
                }

                curr = next;
            }

            xSemaphoreGive(_net_node_mutex);
        }
    }
    
    net_methods_node_t *node = calloc(1, sizeof(net_methods_node_t));
    node->request_method = SUBMIT_DEVICE_STATUS;
    node->param_1 = strdup(version);
    node->param_2 = (void *)(intptr_t)status;
    node->param_3 = error_code ? strdup(error_code) : NULL;
    node->param_4 = describe ? strdup(describe) : NULL;
    _net_node_add(node);
}

void net_upload_device_info(const char *status_name, bool empty, cJSON *json_data){
    if (status_name == NULL || json_data == NULL) {
        ESP_LOGE("NET_DISPATCH", "upload_device_info: invalid parameter");
        return;
    }

    net_methods_node_t *node = (net_methods_node_t *)calloc(1, sizeof(net_methods_node_t));
    if (node == NULL) {
        ESP_LOGE("NET_DISPATCH", "upload_device_info: failed to allocate node");
        return;
    }

    node->request_method = UPLOAD_DEVICE_INFO;
    node->param_1 = strdup(status_name);  // Copy the string
    node->param_2 = (void *)(intptr_t)empty;  // bool -> intptr_t -> void*
    node->param_3 = cJSON_Duplicate(json_data, 1);  // Deep copy the JSON data
    node->param_4 = NULL;  // Currently unused

    _net_node_add(node);
}

void net_upload_log_file(const char *file_name){
    OLOG_INFO("add upload log file node");
    FILE *fp;
    if(file_name == NULL || (fp = fopen(file_name,"r")) == NULL) 
        return;
    else 
        fclose(fp);
    
    net_methods_node_t *node = (net_methods_node_t *)calloc(1, sizeof(net_methods_node_t));
    if (node == NULL) {
        ESP_LOGE("NET_DISPATCH", "upload_device_info: failed to allocate node");
        return;
    }

    node->request_method = GET_PRESIGNED_URL;
    node->param_1 = (void *)strdup(file_name);  // Copy the string

    _net_node_add(node);
}



esp_err_t submit_device_status(const char *version, int status, const char *error_code, const char *describe) {
    if (version == NULL) {
        OLOG_ERROR("Version cannot be NULL");
        return ESP_ERR_INVALID_ARG;
    }

    // Configure the HTTP client
    esp_http_client_config_t config = {
        .url = get_server_url(),
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL) {
        OLOG_ERROR("Failed to initialize HTTP client");
        return ESP_FAIL;
    }

    // Create the JSON request body
    cJSON *post_data = cJSON_CreateObject();
    cJSON_AddStringToObject(post_data, "version", version);
    cJSON_AddNumberToObject(post_data, "status", status);
    
    // Add optional fields
    if (error_code != NULL) {
        cJSON_AddStringToObject(post_data, "errorCode", error_code);
    } else {
        cJSON_AddStringToObject(post_data, "errorCode", "");
    }
    
    if (describe != NULL) {
        cJSON_AddStringToObject(post_data, "describe", describe);
    } else {
        cJSON_AddStringToObject(post_data, "describe", "");
    }

    // Serialize the JSON
    char *post_data_str = cJSON_PrintUnformatted(post_data);
    if (post_data_str == NULL) {
        OLOG_ERROR("Failed to convert JSON to string");
        cJSON_Delete(post_data);
        esp_http_client_cleanup(client);
        return ESP_FAIL;
    }

    // Build the URL path
    char url[256];
    snprintf(url, sizeof(url), "%s/iot-platform/iot-device-resources-server/v1/upgrade", get_server_url());

    // Set up the HTTP request
    esp_http_client_set_url(client, url);
    esp_http_client_set_method(client, HTTP_METHOD_POST);
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_header(client, "FIRMWARE-VERSION", get_fw_version());
    esp_http_client_set_header(client, "Authorization", get_token());

    // Send the request
    esp_err_t err = esp_http_client_open(client, strlen(post_data_str));
    if (err != ESP_OK) {
        OLOG_ERROR("Failed to open HTTP connection: %s", esp_err_to_name(err));
        cJSON_Delete(post_data);
        free(post_data_str);
        esp_http_client_cleanup(client);
        return err;
    }

    // Write the request body
    int wlen = esp_http_client_write(client, post_data_str, strlen(post_data_str));
    if (wlen < 0) {
        OLOG_ERROR("HTTP client write failed");
        cJSON_Delete(post_data);
        free(post_data_str);
        esp_http_client_cleanup(client);
        return ESP_FAIL;
    }

    // Read the response
    int content_length = esp_http_client_fetch_headers(client);
    if (content_length < 0) {
        OLOG_ERROR("HTTP client fetch headers failed");
        cJSON_Delete(post_data);
        free(post_data_str);
        esp_http_client_cleanup(client);
        return ESP_FAIL;
    }

    char output_buffer[HTTP_RECV_BUFFER_SIZE + 1] = {0};
    int data_read = esp_http_client_read_response(client, output_buffer, HTTP_RECV_BUFFER_SIZE);
    if (data_read >= 0) {
        output_buffer[data_read] = '\0';
        OLOG_INFO("HTTP Status = %d, content_length = %"PRId64,
                 esp_http_client_get_status_code(client),
                 esp_http_client_get_content_length(client));
        
        // Write to the log

        // Check the HTTP status code
        int status_code = esp_http_client_get_status_code(client);
        if (status_code >= 200 && status_code < 300) {
            err = ESP_OK;
        } else {
            OLOG_ERROR("HTTP request failed with status code: %d", status_code);
            err = ESP_FAIL;
        }
    } else {
        OLOG_ERROR("HTTP client read response failed");
        err = ESP_FAIL;
    }

    // Release resources
    cJSON_Delete(post_data);
    free(post_data_str);
    esp_http_client_close(client);
    esp_http_client_cleanup(client);

    return err;
}

/**
 * @brief Report the device status to the server
 * 
 * @param status_name Device status name (required)
 * @param empty Whether the data is empty
 * @param json_data JSON data object to send
 * @return esp_err_t 
 */
esp_err_t upload_device_info(const char *status_name, bool empty, cJSON *json_data) {
    if (status_name == NULL) {
        OLOG_ERROR("Status name cannot be NULL");
        return ESP_ERR_INVALID_ARG;
    }

    // Configure the HTTP client
    esp_http_client_config_t config = {
        .url = get_server_url(),
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL) {
        OLOG_ERROR("Failed to initialize HTTP client");
        return ESP_FAIL;
    }

    // Create the JSON request body
    cJSON *post_data = cJSON_CreateObject();
    cJSON_AddBoolToObject(post_data, "empty", empty);
    
    // Merge the data object into the root if it is present and nonempty
    if (json_data != NULL) {
        // Add each key-value pair in json_data to post_data
        cJSON *item = NULL;
        cJSON_ArrayForEach(item, json_data) {
            if (item->string != NULL) {
                // Copy item to post_data
                cJSON *copy = cJSON_Duplicate(item, true);
                if (copy != NULL) {
                    cJSON_AddItemToObject(post_data, item->string, copy);
                }
            }
        }
    }

    // Serialize the JSON
    char *post_data_str = cJSON_PrintUnformatted(post_data);
    if (post_data_str == NULL) {
        OLOG_ERROR("Failed to convert JSON to string");
        cJSON_Delete(post_data);
        esp_http_client_cleanup(client);
        return ESP_FAIL;
    }

    // Build the URL path
    char url[256];
    snprintf(url, sizeof(url), "%s/iot-platform/iot-device-manager-server/v1/upload/info", get_server_url());
    
    // Set up the HTTP request
    esp_http_client_set_url(client, url);
    esp_http_client_set_method(client, HTTP_METHOD_POST);
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_header(client, "FIRMWARE-VERSION", get_fw_version());
    esp_http_client_set_header(client, "Authorization", get_token());
    esp_http_client_set_header(client, "Status-Name", status_name);
    // Send the request
    esp_err_t err = esp_http_client_open(client, strlen(post_data_str));
    if (err != ESP_OK) {
        OLOG_ERROR("Failed to open HTTP connection: %s", esp_err_to_name(err));
        cJSON_Delete(post_data);
        free(post_data_str);
        esp_http_client_cleanup(client);
        return err;
    }

    // Write the request body
    int wlen = esp_http_client_write(client, post_data_str, strlen(post_data_str));
    if (wlen < 0) {
        OLOG_ERROR("HTTP client write failed");
        cJSON_Delete(post_data);
        free(post_data_str);
        esp_http_client_cleanup(client);
        return ESP_FAIL;
    }

    // Read the response
    int content_length = esp_http_client_fetch_headers(client);
    if (content_length < 0) {
        OLOG_ERROR("HTTP client fetch headers failed");
        cJSON_Delete(post_data);
        free(post_data_str);
        esp_http_client_cleanup(client);
        return ESP_FAIL;
    }

    char output_buffer[HTTP_RECV_BUFFER_SIZE + 1] = {0};
    int data_read = esp_http_client_read_response(client, output_buffer, HTTP_RECV_BUFFER_SIZE);
    if (data_read >= 0) {
        output_buffer[data_read] = '\0';
        OLOG_INFO("HTTP Status = %d, content_length = %"PRId64,
                 esp_http_client_get_status_code(client),
                 esp_http_client_get_content_length(client));
        
        // Write to the log

        // Check the HTTP status code
        int status_code = esp_http_client_get_status_code(client);
        if (status_code >= 200 && status_code < 300) {
            err = ESP_OK;
        } else {
            OLOG_ERROR("HTTP request failed with status code: %d", status_code);
            err = ESP_FAIL;
        }
    } else {
        OLOG_ERROR("HTTP client read response failed");
        err = ESP_FAIL;
    }

    // Release resources
    cJSON_Delete(post_data);
    free(post_data_str);
    esp_http_client_close(client);
    esp_http_client_cleanup(client);

    return err;
}

/**
 * @brief Update the file task status on the server
 * 
 * @param task_id_str Task ID
 * @param status Status code (1 = update succeeded, 2 = update failed)
 * @return ESP_OK on success or ESP_FAIL on failure
 */
esp_err_t submit_file_task_status(const char *task_id_str, int status) {
    if (status != 1 && status != 2) {
        OLOG_ERROR("Invalid status code (must be 1 or 2)");
        return ESP_ERR_INVALID_ARG;
    }
    
    if (task_id_str == NULL || strlen(task_id_str) == 0) {
        OLOG_ERROR("Invalid task ID string");
        return ESP_ERR_INVALID_ARG;
    }

    // Configure the HTTP client
    esp_http_client_config_t config = {
        .url = get_server_url(),
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL) {
        OLOG_ERROR("Failed to initialize HTTP client");
        return ESP_FAIL;
    }

    // Create the JSON request body
    cJSON *post_data = cJSON_CreateObject();

    char raw_id[64];
    snprintf(raw_id, sizeof(raw_id), "%s", task_id_str);
    cJSON_AddRawToObject(post_data, "id", raw_id);
    cJSON_AddNumberToObject(post_data, "status", status);

    // Serialize the JSON
    char *post_data_str = cJSON_PrintUnformatted(post_data);
    if (post_data_str == NULL) {
        OLOG_ERROR("Failed to convert JSON to string");
        cJSON_Delete(post_data);
        esp_http_client_cleanup(client);
        return ESP_FAIL;
    }

    // Build the URL path
    char url[256];
    snprintf(url, sizeof(url), "%s/iot-platform/iot-file-task/v1/task/update", get_server_url());

    // Set up the HTTP request
    esp_http_client_set_url(client, url);
    esp_http_client_set_method(client, HTTP_METHOD_POST);
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_header(client, "FIRMWARE-VERSION", get_fw_version());
    esp_http_client_set_header(client, "Authorization", get_token());


    // Send the request
    esp_err_t err = esp_http_client_open(client, strlen(post_data_str));
    if (err != ESP_OK) {
        OLOG_ERROR("Failed to open HTTP connection: %s", esp_err_to_name(err));
        cJSON_Delete(post_data);
        free(post_data_str);
        esp_http_client_cleanup(client);
        return err;
    }

    // Write the request body
    int wlen = esp_http_client_write(client, post_data_str, strlen(post_data_str));
    if (wlen < 0) {
        OLOG_ERROR("HTTP client write failed");
        cJSON_Delete(post_data);
        free(post_data_str);
        esp_http_client_cleanup(client);
        return ESP_FAIL;
    }

    // Read the response
    int content_length = esp_http_client_fetch_headers(client);
    if (content_length < 0) {
        OLOG_ERROR("HTTP client fetch headers failed");
        cJSON_Delete(post_data);
        free(post_data_str);
        esp_http_client_cleanup(client);
        return ESP_FAIL;
    }

    char output_buffer[HTTP_RECV_BUFFER_SIZE + 1] = {0};
    int data_read = esp_http_client_read_response(client, output_buffer, HTTP_RECV_BUFFER_SIZE);
    if (data_read >= 0) {
        output_buffer[data_read] = '\0';
        OLOG_INFO("HTTP Status = %d, content_length = %"PRId64,
                 esp_http_client_get_status_code(client),
                 esp_http_client_get_content_length(client));
        // Check the HTTP status code
        int status_code = esp_http_client_get_status_code(client);
        if (status_code >= 200 && status_code < 300) {
            err = ESP_OK;
        } else {
            OLOG_ERROR("HTTP request failed with status code: %d", status_code);
            err = ESP_FAIL;
        }
    } else {
        OLOG_ERROR("HTTP client read response failed");
        err = ESP_FAIL;
    }

    // Release resources
    cJSON_Delete(post_data);
    free(post_data_str);
    esp_http_client_close(client);
    esp_http_client_cleanup(client);

    return err;
}

esp_err_t send_pir_mqtt_message(uint8_t triggered_count,uint8_t pir1,uint8_t pir2,uint8_t pir3) 
{
    // Generate a random messageId
    char messageId[33];
    snprintf(messageId, sizeof(messageId), "%08" PRIx32 "%08" PRIx32, esp_random(), esp_random());
    
    // Get the current timestamp in milliseconds
    time_t time_stamp = get_system_time_ms();
    
    // Create the JSON object
    cJSON *data = cJSON_CreateObject();
    cJSON_AddStringToObject(data, "messageId", messageId);
    cJSON_AddStringToObject(data, "method", "reported");
    cJSON_AddStringToObject(data, "eventIdentifier", "pir");
    cJSON_AddStringToObject(data, "module", "default");
    
    // Add the output object
    cJSON *output = cJSON_AddObjectToObject(data, "output");
    cJSON_AddNumberToObject(output, "value", triggered_count);
    cJSON_AddNumberToObject(output, "pir1", pir1);
    cJSON_AddNumberToObject(output, "pir2", pir2);
    cJSON_AddNumberToObject(output, "pir3", pir3);
    cJSON_AddNumberToObject(output, "timestamp", (double)time_stamp);
    
    // Convert to a string
    char *data_str = cJSON_PrintUnformatted(data);
    
    // Send the MQTT message
    int msg_id = obbo_mqtt_publish("thing/event/up", data_str);
    
    ESP_LOGI(TAG, "Publishing PIR event: data=%s", data_str);
    
    // Start the MQTT response timer
    if (msg_id >= 0) {
        app_timer_start(TIMER_MQTT_RESPONSE);
    }
    
    // Release resources
    cJSON_Delete(data);
    free(data_str);
    
    return (msg_id >= 0) ? ESP_OK : ESP_FAIL;
}

esp_err_t get_resource_paths(download_info_t* info) {
    if(info == NULL || info->dest_path == NULL) {
        OLOG_ERROR("Invalid parameters");
        return ESP_ERR_INVALID_ARG;
    }

    //Get the download URL from the server
    esp_http_client_config_t config = {
        .url = get_server_url(),
        .timeout_ms = 10000,
        .method = HTTP_METHOD_GET,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL) {
        OLOG_ERROR("Failed to initialize HTTP client");
        return ESP_FAIL;
    }

    // Build the request URL from the original path after stripping the /sdcard prefix
    char request_url[512];
    const char *api_path = info->dest_path;
    if (strncmp(info->dest_path, "/sdcard", 7) == 0) {
        api_path = info->dest_path + 7;  // Skip "/sdcard"
    }
    
    snprintf(request_url, sizeof(request_url), "%s/iot-platform/iot-device-resources-server/v1/appoint?path=%s", get_server_url(), api_path);

    // Set up the HTTP request
    esp_http_client_set_url(client, request_url);
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_header(client, "FIRMWARE-VERSION", get_fw_version());
    esp_http_client_set_header(client, "Authorization", get_token());
    
    OLOG_INFO("获取资源信息: URL=%s", request_url);

    esp_err_t err = ESP_FAIL;
    
    // Send the request
    if (esp_http_client_open(client, 0) == ESP_OK) {
        int content_length = esp_http_client_fetch_headers(client);
        if (content_length >= 0) {
            char response_buffer[1024];
            int data_read = esp_http_client_read_response(client, response_buffer, sizeof(response_buffer) - 1);
            
            if (data_read >= 0) {
                response_buffer[data_read] = '\0';
                
                int status_code = esp_http_client_get_status_code(client);
                if (status_code >= 200 && status_code < 300) {
                    ESP_LOGI("单点下载", "HTTP响应体: %s", response_buffer);
                    // Parse the JSON response
                    cJSON *json = cJSON_Parse(response_buffer);
                    if (json != NULL) {
                        cJSON *data = cJSON_GetObjectItem(json, "data");
                        if (data != NULL) {
                            cJSON *url_item = cJSON_GetObjectItem(data, "url");
                            cJSON *signature_item = cJSON_GetObjectItem(data, "signature");
                            
                            if (url_item != NULL && cJSON_IsString(url_item)) {
                                strncpy(info->src_url, url_item->valuestring, sizeof(info->src_url));
                                info->src_url[sizeof(info->src_url) - 1] = '\0';
                                
                                // Handle the signature field
                                if (signature_item != NULL && cJSON_IsString(signature_item)) {
                                    const char *md5_str = signature_item->valuestring;
                                    // Check that the MD5 checksum has 32 hex digits before processing it
                                    if (md5_str != NULL && strlen(md5_str) ==32) {
                                        hex_string_to_hex_data(md5_str, info->src_md5);
                                        OLOG_INFO("resource MD5: %s", md5_str);
                                    } else {
                                        OLOG_ERROR("Invalid MD5 format, expected 32 hex characters, got %d", strlen(md5_str));
                                        memset(info->src_md5, 0, sizeof(info->src_md5));
                                    }
                                } else {
                                    OLOG_INFO("resource MD5 is not received");
                                    memset(info->src_md5, 0, sizeof(info->src_md5));
                                }
                                
                                OLOG_INFO("资源保存路径: %s", info->dest_path);
                                OLOG_INFO("资源下载路径: %s", info->src_url);
                                err = ESP_OK;
                            } else {
                                OLOG_ERROR("Response does not contain valid URL");
                            }
                        } else {
                            OLOG_ERROR("Response does not contain data field");
                        }
                        cJSON_Delete(json);
                    } else {
                        OLOG_ERROR("Failed to parse JSON response");
                    }
                } else {
                    OLOG_ERROR("HTTP request failed with status code: %d", status_code);
                }
            }
        }
    }

    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    
    return err;
}



static esp_err_t _get_presigned_url(const char *file_name , char **presigned_url_buffer){
    if (file_name == NULL) {
        OLOG_ERROR("_get_presigned_url faild:file name is NULL");
        return ESP_ERR_INVALID_ARG;
    }

    char url_buffer[160];
    snprintf(url_buffer,sizeof(url_buffer),"%s%s?fileName=%s",get_server_url(),"/iot-platform/obboto-base-server/v1/log/getPreSignedUrl",file_name+13);//Strip the leading /sdcard/logs/

    // Configure the HTTP client
    esp_http_client_config_t config = {
        .method = HTTP_METHOD_GET,
        .url = url_buffer,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL) {
        OLOG_ERROR("_get_presigned_url faild:cannt initialize HTTP client");
        return ESP_FAIL;
    }

    esp_http_client_set_header(client, "Authorization", get_token());

    char write_buffer[100];
    snprintf(write_buffer,sizeof(write_buffer),file_name);
    
    esp_err_t err = esp_http_client_open(client, strlen(write_buffer));
    if (err != ESP_OK) {
        OLOG_ERROR("_get_presigned_url faild:HTTP connection: %s", esp_err_to_name(err));
        esp_http_client_cleanup(client);
        return err;
    }


    int wlen = esp_http_client_write(client, write_buffer, strlen(write_buffer));
    if (wlen < 0) {
        OLOG_ERROR("_get_presigned_url faild:HTTP client write failed");
        esp_http_client_cleanup(client);
        return ESP_FAIL;
    }

    int content_length = esp_http_client_fetch_headers(client);
    if (content_length < 0) {
        OLOG_ERROR("_get_presigned_url faild:HTTP client fetch headers failed");
        esp_http_client_cleanup(client);
        return ESP_FAIL;
    }

    char output_buffer[HTTP_RECV_BUFFER_SIZE + 1] = {0};
    int data_read = esp_http_client_read_response(client, output_buffer, HTTP_RECV_BUFFER_SIZE);
    if (data_read >= 0) {
        output_buffer[data_read] = '\0';
        OLOG_INFO("HTTP Status = %d, content_length = %"PRId64,
                 esp_http_client_get_status_code(client),
                 esp_http_client_get_content_length(client));
        
        // Write to the log

        // Check the HTTP status code
        int status_code = esp_http_client_get_status_code(client);
        if (status_code >= 200 && status_code < 300) {
            cJSON *j_root;
            cJSON *j_data;
            if((j_root = cJSON_Parse(output_buffer)) != NULL && (j_data = cJSON_GetObjectItem(j_root, "data"))){
                *presigned_url_buffer = strdup(cJSON_GetStringValue(j_data));
                err = ESP_OK;
            }else
                err = ESP_FAIL;

            if(j_root) cJSON_Delete(j_root);
        } else {
            OLOG_ERROR("HTTP request failed with status code: %d", status_code);
            err = ESP_FAIL;
        }
    } else {
        OLOG_ERROR("HTTP client read response failed");
        err = ESP_FAIL;
    }

    esp_http_client_close(client);
    esp_http_client_cleanup(client);

    return err;
}

static esp_err_t _upload_log_file(const char *file_path , char *presigned_url_buffer){
    FILE *fp = fopen(file_path, "rb");
    if (!fp) {
        OLOG_ERROR("_upload_log_file fail:open %s error", file_path);
        return ESP_FAIL;
    }

    // Get the file size
    struct stat st;
    if (stat(file_path, &st) != 0) {
        fclose(fp);
        OLOG_ERROR("_upload_log_file fail:file error");
        return ESP_FAIL;
    }
    size_t filesize = st.st_size;

    OLOG_INFO("_upload_log_file file size:%d", (int)filesize);

    esp_http_client_config_t config = {
        .url = presigned_url_buffer,
        .method = HTTP_METHOD_PUT,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);

    // Set Content-Length from the file size
    esp_err_t err = esp_http_client_open(client, filesize);

    if (err != ESP_OK) {
        OLOG_ERROR("_upload_log_file fail:http error code %s",esp_err_to_name(err));
        fclose(fp);
        esp_http_client_cleanup(client);
        return err;
    }

    // Write the file contents in chunks
    char buffer[1024];
    size_t read_len;
    while ((read_len = fread(buffer, 1, sizeof(buffer), fp)) > 0) {
        int wlen = esp_http_client_write(client, buffer, read_len);
        if (wlen < 0) {
            OLOG_ERROR("_upload_log_file fail:write failed");
            fclose(fp);
            esp_http_client_cleanup(client);
            return ESP_FAIL;
        }
    }

    fclose(fp);

    int status_code = esp_http_client_get_status_code(client);
    if (status_code==0 ||(status_code >= 200 && status_code <= 300))//Using HTTP for an HTTPS URL produces a return value of 0
    {
        OLOG_INFO("_upload_log_file:upload %s done http code %d",file_path,status_code);
        if (strstr(file_path,"nolog_reason.txt") == NULL)
            unlink(file_path);
        err = ESP_OK;
    }else{
        OLOG_ERROR("_upload_log_file fail:http code %d",status_code);
        err = ESP_FAIL;
    }

    esp_http_client_cleanup(client);
    return err;
}