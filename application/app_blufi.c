#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_system.h"
#include "esp_mac.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "nvs_flash.h"
#include "esp_blufi.h"
#include "cJSON.h"
#include "system_manage.h"
#include "olog.h"
#include "app_scene.h"
#include "app_ui.h"
#include "app_music.h"
#include "esp_log.h"

#include <dirent.h>
#include <sys/stat.h>
#include "esp_random.h"


void blufi_dh_negotiate_data_handler(uint8_t *data, int len, uint8_t **output_data, int *output_len, bool *need_free);
int blufi_aes_encrypt(uint8_t iv8, uint8_t *crypt_data, int crypt_len);
int blufi_aes_decrypt(uint8_t iv8, uint8_t *crypt_data, int crypt_len);
uint16_t blufi_crc_checksum(uint8_t iv8, uint8_t *data, int len);

int blufi_security_init(void);
void blufi_security_deinit(void);
int esp_blufi_gap_register_callback(void);
esp_err_t esp_blufi_host_init(void);
esp_err_t esp_blufi_host_and_cb_init(esp_blufi_callbacks_t *callbacks);
esp_err_t esp_blufi_host_deinit(void);
esp_err_t esp_blufi_controller_init(void);
esp_err_t esp_blufi_controller_deinit(void);

static wifi_config_t sta_config = {
    .sta.scan_method = WIFI_ALL_CHANNEL_SCAN
};//WIFI_ALL_CHANNEL_SCAN

static bool gl_sta_connected = false;
static bool gl_sta_got_ip = false;
static bool gl_sta_is_connecting = false;

static bool gl_net_is_connected = false;

static bool gl_ble_is_open = false;
static bool gl_ble_is_connected = false;

static uint16_t gl_ap_nums = 0;
static wifi_ap_record_t *gl_ap_list = NULL; 
static esp_blufi_ap_record_t * gl_blufi_ap_list;
static esp_blufi_extra_info_t gl_sta_conn_info = {0};//Stores the current connection information?

static void wifi_start_connect_user_callback();
// static void wifi_connect_success_user_callback();
static void wifi_disconnect_user_callback();
// static void wifi_connect_fail_user_callback();

#define CONNECTING_GIF_PATH         "/sdcard/cartoon/states/wificonnecting.gif"
#define CONNECT_SUCCESS_GIF_PATH    "/sdcard/cartoon/states/wifisuccess.gif"
#define CONNECT_WIFI_FAIL_GIF_PATH  "/sdcard/cartoon/states/wififail.gif"

//For production testing

int pir_num = -1;
int gss = -1;

static facory_fpc_task_handle = NULL;
static fpc_aging_task_handle = NULL;
QueueHandle_t _fpc_queue;

static fpc_aging_task(void *param) {
    int age_min = (int)param;
    uint8_t write[3] = {255,255,255};
    uint8_t black[3] = {0,0,0};
    uint8_t red  [3] = {255,0,0};
    uint8_t green[3] = {0,255,0};
    uint8_t blue [3] = {0,0,255};
    int runtime_s = 0;
    OLOG_INFO("start aging for %d min",age_min);
    while (runtime_s < age_min*60) {
        ws2812_screen_clear(write);
        vTaskDelay(1*1000);runtime_s++;
        ws2812_screen_clear(black);
        vTaskDelay(1*1000);runtime_s++;
        ws2812_screen_clear(red);
        vTaskDelay(1*1000);runtime_s++;
        ws2812_screen_clear(green);
        vTaskDelay(1*1000);runtime_s++;
        ws2812_screen_clear(blue);
        vTaskDelay(1*1000);runtime_s++;
    }
    OLOG_INFO("aging done");
    ws2812_screen_clear(black);
    fpc_aging_task_handle = NULL;
    vTaskDelete(NULL);
}

static facory_fpc_task(void *param) {
    uint8_t color[3];
    uint8_t clear[3] = {0,0,0};
    while ((1)) {
        if (xQueueReceive(_fpc_queue, &color, portMAX_DELAY) == pdTRUE) {
            if (color[0] == 66 && color[1] == 66 && color[2] == 66) {
                ui_show_gif("/sdcard/cartoon/atmospheric/atmos_LoveBloom.gif", true, CLEAR_AFTER_SHOW);
                vTaskDelay(6*1000);
                ui_clear();
                continue;
            }
            if (color[0] == 88) {
                if (fpc_aging_task_handle == NULL) {
                    int age_min = color[1]*100 +  color[2];
                    xTaskCreate(fpc_aging_task,"fpc_aging_task",4*1024,(void*)age_min,7,&fpc_aging_task_handle);
                }
            }
            
            ws2812_screen_clear(color);
            vTaskDelay(12*1000);
            ws2812_screen_clear(clear);
        }
    }
    vTaskDelete(NULL);
}
//

/**
 * @description: Start connecting to the configured Wi-Fi network. This resets the retry counter
 * and attempts the connection. The connection status is updated and the connection details are recorded.
 * @return {*} None. The connection state is updated through gl_sta_is_connecting.
 */
static void wifi_connect(void) {
    gl_sta_is_connecting = true;
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_connect();
}

static void wifi_disconnect(void) {
    if (gl_sta_connected)
    {
        esp_wifi_disconnect();
    }
}

/**
 * @description: Attempt to reconnect to the configured Wi-Fi network after a delay
 * @return
 */
static bool wifi_reconnect(void) {
    wifi_disconnect();
    wifi_connect();
    return true;
}

/**
 * @description: 
 * Handle IP events related to Wi-Fi, in particular IP_EVENT_STA_GOT_IP,
 * which indicates that the station obtained an IP address. This handler does the following.
 * 1. Set the connected bit in the Wi-Fi event group.
 * 2. Read the current Wi-Fi mode.
 * 3. Prepare additional Wi-Fi connection details.
 * 4. If BLE is connected, send a Wi-Fi connection report via BluFi.
 * 5. Save the Wi-Fi configuration in nonvolatile storage (NVS).
 * @param {void*} arg User-defined event handler argument (unused).
 * @param {esp_event_base_t} event_base Event base (unused).
 * @param {int32_t} event_id ID of the event being handled.
 * @param {void*} event_data Additional event data (unused).
 * @return NULL
 */
static void ip_event_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data)
{
    switch (event_id) {
    case IP_EVENT_STA_GOT_IP: {
        gl_sta_got_ip = true;

        if (gl_ble_is_open)
        {
            logo_led_blink(COLOR_YELLOW, 1000, 1000, -1, NULL);
            char buffer[64] = "{\"result\":\"failed\",\"errCode\":2}";//The AP has no Internet connection
            const bool backend_configured = get_server_url()[0] != '\0';
            gl_net_is_connected = !backend_configured;
            for (uint8_t retry = 0; !gl_net_is_connected && retry < 10; ++retry) {
                esp_err_t result = update_token();
                if (result == ESP_OK) {
                    gl_net_is_connected = true;
                    break;
                }
                OLOG_ERROR("Could not authenticate with the configured backend");
                if (result == ESP_ERR_INVALID_STATE) {
                    break;
                }
                vTaskDelay(pdMS_TO_TICKS(3000));
            }

            if (gl_net_is_connected) {
                snprintf(buffer, sizeof(buffer), "{\"result\":\"success\"}");
                ESP_LOGI("blufi_ip_event", "Internet is reachable!");

                logo_led_on(COLOR_WHITE);
                ui_show_gif(CONNECT_SUCCESS_GIF_PATH, false, NULL);
                if (backend_configured) {
                    system_enter_online();
                }

                if (gl_ble_is_connected)
                {
                    ESP_LOGI("blufi_ip_event", "Send device info to App, %s", buffer);
                    esp_blufi_send_custom_data((uint8_t *)buffer, strlen(buffer));
                    vTaskDelay(pdMS_TO_TICKS(10));
                    esp_blufi_send_wifi_conn_report(WIFI_MODE_STA, ESP_BLUFI_STA_CONN_SUCCESS, 0, &gl_sta_conn_info);
                    OLOG_WARN("发送配网成功到App");
                    app_blufi_close();
                }
            }else{
                ESP_LOGW("blufi_ip_event", "Internet is NOT reachable!");
                // wifi_disconnect_user_callback();
                system_enter_offline();
                ui_clear_string();
                ui_show_string(21, 0, "SERVER ERROR", COLOR_YELLOW, FONT_1206);
                ui_enable_string();
                ui_flush();
                logo_led_on(COLOR_RED);
                    if (gl_ble_is_connected)
                    {
                        ESP_LOGI("blufi_ip_event", "Send device info to App, %s", buffer);
                        esp_blufi_send_custom_data((uint8_t *)buffer, strlen(buffer));
                        vTaskDelay(pdMS_TO_TICKS(10));
                        esp_blufi_send_wifi_conn_report(WIFI_MODE_STA, ESP_BLUFI_STA_NO_IP, 0, &gl_sta_conn_info);
                        OLOG_WARN("发送配网失败到App");
                    }
                    //Reboot immediately
                    vTaskDelay(pdMS_TO_TICKS(60*1000));
                    ui_clear();
                    int *ptr = NULL;
                    *ptr = 42;  // Dereference a null pointer to trigger a crash
            }
            
            uint32_t value = 0;
            set_user_data_by_key("factory_reset", &value, sizeof(value));
            esp_wifi_set_storage(WIFI_STORAGE_FLASH);//Save to NVS
            esp_wifi_set_config(WIFI_IF_STA, &sta_config);
        }else{
            ui_show_gif(CONNECT_SUCCESS_GIF_PATH, false, (ui_callback)ui_restore_saved_gif);
        }
        break;
    }
    default:
        break;
    }
    return;
}

static void blufi_send_wifi_list(void){
    if (gl_ble_is_connected == true) {
        cJSON *root = cJSON_CreateArray();// Create the root JSON array
        if(gl_ap_nums!=0 && gl_blufi_ap_list!=NULL){
            // esp_blufi_send_wifi_list(gl_ap_nums, gl_blufi_ap_list);
            // esp_blufi_send_custom_data((uint8_t *)gl_blufi_ap_list, sizeof(esp_blufi_ap_record_t)*gl_ap_nums);

            if (root == NULL) {
                return NULL;
            }

            for (int i = 0; i < gl_ap_nums; i++) {
                cJSON *ap_obj = cJSON_CreateObject();  // Create a JSON object for each AP
                if (ap_obj == NULL) {
                    cJSON_Delete(root);
                    return;
                }

                // Add the SSID string
                cJSON_AddStringToObject(ap_obj, "ssid", (const char *)gl_blufi_ap_list[i].ssid);

                // Add the RSSI value
                cJSON_AddNumberToObject(ap_obj, "rssi", gl_blufi_ap_list[i].rssi);

                // Append the object to the array
                cJSON_AddItemToArray(root, ap_obj);
            }

            // Serialize the JSON (cJSON_PrintUnformatted produces a smaller string)
            char *json_str = cJSON_PrintUnformatted(root);
            esp_blufi_send_custom_data((uint8_t *)json_str, strlen(json_str));
            free(json_str);
            
            // printf("size:%d\n",sizeof(esp_blufi_ap_record_t));
            // for (int i = 0; i < gl_ap_nums; i++)
            // {
            //    printf("%s %d\n",(char *)((gl_blufi_ap_list+i)->ssid),(char *)((gl_blufi_ap_list+i)->rssi));
            // }
        }
        if(root != NULL) cJSON_Delete(root);  // Release the cJSON object. The serialized string remains valid.
    }
}

/**
 * @description: Handle Wi-Fi events. Dispatch by Wi-Fi event ID
 * for connection, disconnection, scan completion, and other events. The handler does the following.
 * 1. Start a Wi-Fi connection.
 * 2. Record the connection state and details.
 * 3. Handle AP startup and connection state.
 * 4. Handle scan completion and send the list of available APs. 
 * @param {void*} arg User-defined event handler argument (unused).
 * @param {esp_event_base_t} event_base Event base (unused).
 * @param {int32_t} event_id ID of the event being handled.
 * @param {void*} event_data Additional data for this event.
 * @return {*} None.
 */
static void wifi_event_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data)
{
    wifi_event_sta_connected_t *event;
    wifi_event_sta_disconnected_t *disconnected_event;
    wifi_mode_t mode;

    static uint8_t wifi_dcnct_retry_times = 0;

    switch (event_id) {
    case WIFI_EVENT_STA_START:
        esp_wifi_set_ps(WIFI_PS_NONE);
        gl_sta_connected = false;
        gl_sta_is_connecting = false; 
        gl_sta_got_ip = false;
        gl_net_is_connected = false;
        break;
    case WIFI_EVENT_STA_CONNECTED:
        gl_sta_connected = true;
        gl_sta_is_connecting = false;
        memcpy(gl_sta_conn_info.sta_bssid, ((wifi_event_sta_connected_t*)event_data)->bssid, 6);
        wifi_dcnct_retry_times = 0;
        break;
    case WIFI_EVENT_STA_DISCONNECTED:
        gl_sta_connected = false;
        gl_sta_got_ip = false;
        gl_net_is_connected = false;
        /*
        201 - HANDSHAKE_TIMEOUT
        202 - AP_NOT_FOUND
        203 - INVALID_PMK
        204 - DHCP_TIMEOUT
        15  WIFI_REASON_MIC_FAILURE  MIC verification failed (cryptographic authentication failed)
        17  WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT  Four-way handshake timed out (most common with an incorrect password)
        201 WIFI_REASON_AUTH_FAIL  Authentication failed (possibly an incorrect password)
        203 WIFI_REASON_HANDSHAKE_TIMEOUT  Handshake timed out (possibly an incorrect password)
        */
        // uint8_t reason = ((wifi_event_sta_disconnected_t*)event_data)->reason;
        // static uint8_t already_sended = 0;
        // //Known bug. An incorrect password can also alternate between reasons 15 and 205.
        // if(reason==201 || reason==15 || reason==205){// Incorrect password
        //     if (gl_ble_is_open && gl_ble_is_connected && !already_sended)
        //     {
        //         const char *msg = "{\"result\":\"failed\",\"errCode\":1}\0";// Not connected to the router
        //         OLOG_WARN("Send device info to App, %s", msg);
        //         esp_blufi_send_custom_data((uint8_t *)msg, strlen(msg));
        //         esp_blufi_send_wifi_conn_report(WIFI_MODE_STA, ESP_BLUFI_STA_CONN_FAIL, 0, &gl_sta_conn_info);
        //         already_sended = 1;
        //     }
        //     wifi_connect_fail_user_callback();
        // }else{// Possible disconnect reasons are 8, 201, and 202
        //     already_sended = 0;
        //     // wifi_disconnect_user_callback();
        //     wifi_reconnect();
        // }
        // OLOG_WARN("DISCONNECTED_REASON %d", reason);



        OLOG_WARN("DISCONNECTED_REASON %d",  ((wifi_event_sta_disconnected_t*)event_data)->reason);
        static uint8_t blufi_wifi_retry_times = 0;
        if (gl_ble_is_open)//While BluFi is active, attempt to connect promptly so the user gets a result
        {
            if (blufi_wifi_retry_times < 10)
            {
                wifi_reconnect();
                blufi_wifi_retry_times++;
                logo_led_on(COLOR_BLUE);
            }else{
                if (gl_ble_is_connected)
                {
                    const char *msg = "{\"result\":\"failed\",\"errCode\":1}\0";//Not connected to the router
                    OLOG_WARN("Send device info to App, %s", msg);
                    esp_blufi_send_custom_data((uint8_t *)msg, strlen(msg));
                    blufi_wifi_retry_times = 0;//Reset the retry count without reconnecting. This is expected to leave retries stopped (untested).
                    ui_clear_string();
                    ui_show_string(21, 0, "ROUTER FAIL", COLOR_YELLOW, FONT_1206);
                    ui_enable_string();
                    ui_flush();
                    logo_led_blink(COLOR_RED, 1000, 1000, -1, NULL);// Show the failure state
                }
            }
        }else{//Reconnect with backoff
            //Disable automatic BluFi startup for now because memory is low
            // Start BluFi after repeated reconnection failures
            // static const uint8_t wifi_retry_max = 20;
            // if (wifi_dcnct_retry_times > wifi_retry_max) {
            //     OLOG_ERROR("wrong password begin into blufi\n");
            //     app_blufi_open();
            //     ui_show_gif("/sdcard/cartoon/states/wificonnecting.gif", false, CLEAR_AFTER_SHOW);
            // } else {
            //     logo_led_blink(COLOR_RED, 1000, 1000, -1, NULL);// Show the failure state
            //     ui_show_gif("/sdcard/cartoon/states/wififail.gif", true, CLEAR_AFTER_SHOW);
            //     vTaskDelay(pdMS_TO_TICKS(wifi_dcnct_retry_times * 3 * 1000));// Increase the delay with each retry
            //     wifi_reconnect();// Continue reconnecting
            //     wifi_dcnct_retry_times++;
            // }

            logo_led_blink(COLOR_RED, 1000, 1000, -1, NULL);// Show the failure state
            bool need_resume = (!is_in_scene()) && is_showing_gif();
            if ( need_resume ) {
                ui_save_current_gif();
            }
            ui_show_gif(CONNECT_WIFI_FAIL_GIF_PATH, true, NULL);
            system_enter_offline();
            vTaskDelay(pdMS_TO_TICKS(wifi_dcnct_retry_times * 3 * 1000));// Increase the delay with each retry
            wifi_reconnect();// Continue reconnecting
            wifi_dcnct_retry_times++;
        }
        break;
    case WIFI_EVENT_SCAN_DONE: {
        esp_wifi_scan_get_ap_num(&gl_ap_nums);
        if (gl_ap_nums == 0) {
            OLOG_INFO("Nothing AP found");
            break;
        }
        if (gl_ap_list != NULL)
        {
            free(gl_ap_list);
            gl_ap_list = NULL;
        }
        gl_ap_list = (wifi_ap_record_t *)malloc(sizeof(wifi_ap_record_t) * gl_ap_nums);
        if (gl_ap_list == NULL) {
            OLOG_ERROR("malloc error, ap_list is NULL");
            esp_wifi_clear_ap_list();
            break;
        }
        ESP_ERROR_CHECK(esp_wifi_scan_get_ap_records(&gl_ap_nums, gl_ap_list));

        if (gl_blufi_ap_list != NULL)
        {
            free(gl_blufi_ap_list);
            gl_blufi_ap_list = NULL;
        }
        gl_blufi_ap_list = (esp_blufi_ap_record_t *)malloc(sizeof(esp_blufi_ap_record_t) * gl_ap_nums);
        if (gl_blufi_ap_list == NULL) {
            OLOG_ERROR("malloc error, blufi_ap_list is NULL");
            free(gl_ap_list);
            gl_ap_list = NULL;
            break;
        }
        for (int i = 0; i < gl_ap_nums; ++i)
        {
            gl_blufi_ap_list[i].rssi = gl_ap_list[i].rssi;
            memcpy(gl_blufi_ap_list[i].ssid, gl_ap_list[i].ssid, sizeof(gl_ap_list[i].ssid));
        }

        blufi_send_wifi_list();
        break;
    }
    default:
        break;
    }
    return;
}


/**
 * @description: Initialize Wi-Fi on the ESP32-S3 so the device can join a network
 * Initialize network interfaces, register event handlers, and initialize the Wi-Fi driver
 * @return NULL
 */
static esp_err_t wifi_init(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_t *sta_netif = esp_netif_create_default_wifi_sta();
    assert(sta_netif);
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &ip_event_handler, NULL));

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());

    return ESP_OK;
}

/**
 * @description: Handle BluFi events. Dispatch by event type
 * for initialization, connection, disconnection, Wi-Fi mode changes, AP connection requests, and errors.
 * The handler does the following.
 * 1. Start advertising after initialization.
 * 2. Handle BLE connection and disconnection events.
 * 3. Set the Wi-Fi operating mode.
 * 4. Handle requests to connect to or disconnect from an AP.
 * 5. Handle Wi-Fi status and error reports.
 * 6. Handle Wi-Fi scan list requests and incoming custom data.
 * @param {esp_blufi_cb_event_t} event Type of event being handled.
 * @param {esp_blufi_cb_param_t} *param Pointer to the parameters for this event.
 * @return {*} None.
 */
static void blufi_event_callback(esp_blufi_cb_event_t event, esp_blufi_cb_param_t *param)
{
    wifi_scan_config_t scanConf = {
        .ssid = NULL,
        .bssid = NULL,
        .channel = 0,
        .show_hidden = false
    };
    switch (event) {
    case ESP_BLUFI_EVENT_INIT_FINISH:
        OLOG_INFO("Blufi init finish");
        esp_blufi_adv_start();//The advertising name must be changed within ESP-IDF
        esp_wifi_scan_start(&scanConf, false);
        logo_led_blink(COLOR_WHITE, 1000, 1000, -1, NULL);
        break;
    case ESP_BLUFI_EVENT_DEINIT_FINISH:
        if (gl_ap_list!=NULL){
            free(gl_ap_list);
            gl_ap_list = NULL;
        }
        if (gl_blufi_ap_list!=NULL){
            free(gl_blufi_ap_list);
            gl_blufi_ap_list = NULL;
        }
        gl_ap_nums=0;
        gl_ble_is_connected = false;
        OLOG_INFO("Blufi deinit finish");
        break;
    case ESP_BLUFI_EVENT_BLE_CONNECT:
        OLOG_INFO("Blufi ble connect");
        gl_ble_is_connected = true;
        esp_blufi_adv_stop();
        blufi_security_init();
        logo_led_blink(COLOR_BLUE, 1000, 1000, -1, NULL);
        break;
    case ESP_BLUFI_EVENT_BLE_DISCONNECT:
        OLOG_INFO("Blufi ble disconnect");
        gl_ble_is_connected = false;
        blufi_security_deinit();
        esp_blufi_adv_start();
        logo_led_blink(COLOR_WHITE, 1000, 1000, -1, NULL);
        break;
    case ESP_BLUFI_EVENT_REQ_CONNECT_TO_AP:
        OLOG_INFO("Blufi requset wifi connect to AP");
        /* there is no wifi callback when the device has already connected to this wifi
        so disconnect wifi before connection.
        */
        wifi_disconnect();
        esp_wifi_set_storage(WIFI_STORAGE_RAM);  // Disable NVS storage
        esp_wifi_set_config(WIFI_IF_STA, &sta_config);
        wifi_connect();
        break;
    case ESP_BLUFI_EVENT_REPORT_ERROR:
        OLOG_ERROR("Blufi report error, error code %d\n", param->report_error.state);
        esp_blufi_send_error_info(param->report_error.state);
        break;
    case ESP_BLUFI_EVENT_GET_WIFI_STATUS: {
        if (gl_sta_is_connecting)
        {     
            esp_blufi_send_wifi_conn_report(WIFI_MODE_STA,  gl_net_is_connected ? ESP_BLUFI_STA_CONN_SUCCESS : ESP_BLUFI_STA_CONNECTING, 0, &gl_sta_conn_info);
        }else{
            esp_blufi_send_wifi_conn_report(WIFI_MODE_STA,  gl_sta_connected ? ESP_BLUFI_STA_NO_IP : ESP_BLUFI_STA_CONN_FAIL, 0, &gl_sta_conn_info);
        }
        OLOG_INFO("Blufi get wifi status from AP");
        break;
    }
    case ESP_BLUFI_EVENT_RECV_SLAVE_DISCONNECT_BLE:
        OLOG_INFO("blufi close a gatt connection");
        esp_blufi_disconnect();
        break;
    case ESP_BLUFI_EVENT_DEAUTHENTICATE_STA:
        break;
	case ESP_BLUFI_EVENT_RECV_STA_BSSID:
        break;
	case ESP_BLUFI_EVENT_RECV_STA_SSID:
        strncpy((char *)sta_config.sta.ssid, (char *)param->sta_ssid.ssid, param->sta_ssid.ssid_len);
        sta_config.sta.ssid[param->sta_ssid.ssid_len] = '\0';
        gl_sta_conn_info.sta_ssid = sta_config.sta.ssid;
        gl_sta_conn_info.sta_ssid_len = param->sta_ssid.ssid_len;
        break;
	case ESP_BLUFI_EVENT_RECV_STA_PASSWD:
        strncpy((char *)sta_config.sta.password, (char *)param->sta_passwd.passwd, param->sta_passwd.passwd_len);
        sta_config.sta.password[param->sta_passwd.passwd_len] = '\0';
        break;
    case ESP_BLUFI_EVENT_GET_WIFI_LIST:
        blufi_send_wifi_list();

        esp_err_t ret = esp_wifi_scan_start(&scanConf, false);
        if (ret != ESP_OK) {
            esp_blufi_send_error_info(ESP_BLUFI_WIFI_SCAN_FAIL);
        }
        break;
    case ESP_BLUFI_EVENT_RECV_CUSTOM_DATA:
            // Print very short payloads directly
        if (param->custom_data.data_len > 1) {
            // For longer payloads, ensure null termination before printing
            char *safe_str = malloc(param->custom_data.data_len + 1);
            if (safe_str) {
                memcpy(safe_str, param->custom_data.data, param->custom_data.data_len);
                safe_str[param->custom_data.data_len] = '\0';  // Ensure the string is null-terminated
                if (param->custom_data.data_len == 8) {
                    if(strcmp(safe_str,"pir_exit") == 0){
                        app_hmi_set_interactive(0);
                        pir_num = -1;
                        esp_blufi_send_custom_data((uint8_t *)"pir_exit", strlen("pir_exit"));
                    }else if(strcmp(safe_str,"pirtest0") == 0){
                        app_hmi_set_interactive(0);
                        app_hmi_set_interactive(1);
                        pir_num = 0;
                    }else if(strcmp(safe_str,"pirtest1") == 0){
                        app_hmi_set_interactive(0);
                        app_hmi_set_interactive(1);
                        pir_num = 1;
                    }else if(strcmp(safe_str,"fpc_test") == 0){
                        uint8_t color[3] = {255, 0, 0};
                        xQueueSend(_fpc_queue, &color, 0);
                        color[0] = 0;
                        color[1] = 255;
                        xQueueSend(_fpc_queue, &color, 0);
                        color[1] = 0;
                        color[2] = 255;
                        xQueueSend(_fpc_queue, &color, 0);
                        color[0] = 66;
                        color[1] = 66;
                        color[2] = 66;
                        xQueueSend(_fpc_queue, &color, 0);
                        esp_blufi_send_custom_data((uint8_t *)"fpc_test", strlen("fpc_test"));
                    }else if(strcmp(safe_str,"ado_test") == 0){
                        extern void factory_audio_test(void);
                        factory_audio_test();
                        esp_blufi_send_custom_data((uint8_t *)"ado_test", strlen("ado_test"));
                    }else if(strcmp(safe_str,"gss_test") == 0){
                        gss = 1;
                    }else if(strcmp(safe_str,"wifitest") == 0){
                        wifi_scan_config_t scanConf = {
                            .ssid = NULL,
                            .bssid = NULL,
                            .channel = 0,
                            .show_hidden = false
                        };
                        esp_err_t ret = esp_wifi_scan_start(&scanConf, false);
                        if (ret != ESP_OK) {
                            esp_blufi_send_error_info(ESP_BLUFI_WIFI_SCAN_FAIL);
                        }
                    }else if (strstr(safe_str,"age_") == safe_str) {
                        int age_min = atoi(safe_str+4);
                        OLOG_INFO("rec aging msg for %d min",age_min);
                        uint8_t color[3] = {88, 00, 00};
                        color[1] = age_min/100;
                        color[2] = age_min%100;
                        xQueueSend(_fpc_queue, &color, 0);
                        esp_blufi_send_custom_data((uint8_t *)safe_str, strlen(safe_str));
                    }else if (strcmp(safe_str,"deviceid") == 0) {
                        const device_info_t *dev_info = get_device_info();
                        esp_blufi_send_custom_data((uint8_t *)dev_info->device_id, strlen(dev_info->device_id));
                    }else if (strcmp(safe_str,"d_fw_ver") == 0) {
                        const char *version = get_fw_version();
                        esp_blufi_send_custom_data((uint8_t *)version, strlen(version));
                    }
                    
                }else if (param->custom_data.data_len == 5) {
                    if (strcmp(safe_str, "lucky") == 0) {
                        const char *folder = "/sdcard/cartoon/atmospheric";
                        DIR *dir = opendir(folder);
                        if (dir) {
                            struct dirent *entry;
                            char selected_path[256] = {0};
                            uint32_t count = 0;
                            while ((entry = readdir(dir)) != NULL) {
                                if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
                                char full_path[256];
                                snprintf(full_path, sizeof(full_path), "%s/%s", folder, entry->d_name);
                                struct stat st;
                                if (stat(full_path, &st) == 0 && S_ISREG(st.st_mode)) {
                                    const char *dot = strrchr(entry->d_name, '.');
                                    if (dot && strcasecmp(dot, ".gif") == 0) {
                                        count++;
                                        if ((esp_random() % count) == 0) {
                                            strncpy(selected_path, full_path, sizeof(selected_path) - 1);
                                            selected_path[sizeof(selected_path) - 1] = '\0';
                                        }
                                    }
                                }
                            }
                            closedir(dir);
                            if (selected_path[0] != '\0') {
                                ui_show_gif(selected_path, true, CLEAR_AFTER_SHOW);
                                esp_blufi_send_custom_data((uint8_t *)selected_path, strlen(selected_path));
                            } else {
                                esp_blufi_send_custom_data((uint8_t *)"no_gif", strlen("no_gif"));
                            }
                        } else {
                            esp_blufi_send_custom_data((uint8_t *)"no_dir", strlen("no_dir"));
                        }
                    } else if (strcmp(safe_str, "emoji") == 0) {
                        const char *emojis[] = {
                            "/sdcard/cartoon/general/crash.gif",
                            "/sdcard/cartoon/general/Dizzy.gif",
                            "/sdcard/cartoon/general/Eureka.gif",
                            "/sdcard/cartoon/general/IdeaSpark.gif",
                            "/sdcard/cartoon/general/Query.gif",
                            "/sdcard/cartoon/general/Shock.gif",
                            "/sdcard/cartoon/general/wink.gif",
                            "/sdcard/cartoon/general/Wow.gif"
                        };
                        int idx = esp_random() % (sizeof(emojis) / sizeof(emojis[0]));
                        ui_show_gif(emojis[idx], true, CLEAR_AFTER_SHOW);
                        esp_blufi_send_custom_data((uint8_t *)emojis[idx], strlen(emojis[idx]));
                    }
                }
                free(safe_str);
            } else {
                // If allocation fails, print the data in hexadecimal
                    OLOG_WARN("Could not allocate BluFi command buffer");
            }
        }
        // Make a null-terminated copy of the string
        char *safe_data = malloc(param->custom_data.data_len + 1);
        if (safe_data == NULL) {
            OLOG_ERROR("Failed to allocate memory for safe_data");
            break;
        }
        memcpy(safe_data, param->custom_data.data, param->custom_data.data_len);
        safe_data[param->custom_data.data_len] = '\0';
        
        char buffer[256] = {0};
        if ((strstr(safe_data, "deviceInfo") != NULL) || (strstr(safe_data, "6:xxx") != NULL)) {
            device_info_t *dev_info = get_device_info();
            snprintf(buffer, sizeof(buffer), "{\"productId\":\"%s\",\"deviceId\":\"%s\"}", dev_info->product_id, dev_info->device_id);
            esp_blufi_send_custom_data((uint8_t *)buffer, strlen(buffer));
        } else if (strstr(safe_data, "connectResult") != NULL) {
            // if (gl_sta_got_ip) {
            //     if (gl_net_is_connected) {
            //         snprintf(buffer, sizeof(buffer), "{\"result\":\"success\"}");
            //         OLOG_WARN("Send device info to App, %s", buffer);
            //         esp_blufi_send_custom_data((uint8_t *)buffer, strlen(buffer));
            //     } else {
            //         snprintf(buffer, sizeof(buffer), "{\"result\":\"failed\",\"errCode\":2}");// The AP has no Internet connection
            //         OLOG_WARN("Send device info to App, %s", buffer);
            //         esp_blufi_send_custom_data((uint8_t *)buffer, strlen(buffer));
            //     }
            // } else {
            //     snprintf(buffer, sizeof(buffer), "{\"result\":\"failed\",\"errCode\":1}");// Not connected to the router
            //     OLOG_WARN("Send device info to App, %s", buffer);
            //     esp_blufi_send_custom_data((uint8_t *)buffer, strlen(buffer));
            // }
        }else if (strstr(safe_data, "wifiList") != NULL){
            blufi_send_wifi_list();
            wifi_scan_config_t scanConf = {
                .ssid = NULL,
                .bssid = NULL,
                .channel = 0,
                .show_hidden = false
            };
            esp_err_t ret = esp_wifi_scan_start(&scanConf, false);
            if (ret != ESP_OK) {
                esp_blufi_send_error_info(ESP_BLUFI_WIFI_SCAN_FAIL);
            }
        }else if(strstr(safe_data, "wifiInfo") != NULL){
            wifi_config_t conf;
            esp_wifi_get_config(WIFI_IF_STA, &conf);

            esp_blufi_send_custom_data((uint8_t *)conf.sta.ssid, strlen(conf.sta.ssid));

        }
        
        
        // Free the allocated memory
        free(safe_data);
        break; 
    default:
        break;
    }
}



bool is_wifi_connected(void) {
    return gl_sta_connected && gl_sta_got_ip;
}

bool is_net_connected(void) {
    return gl_net_is_connected;
}

bool is_blufi_connected(void) {
    return gl_ble_is_connected;
}

esp_err_t app_wifi_init(void) {
    return wifi_init();
}

void app_wifi_connect(void) {
    esp_wifi_get_config(WIFI_IF_STA, &sta_config);
    wifi_connect();
}

esp_err_t app_blufi_open(void) {
    if (gl_ble_is_open) {
        return ESP_FAIL;
    }
    esp_err_t ret = esp_blufi_controller_init();
    esp_bt_dev_set_device_name("ESP32-BLUFI");
    if(ret != ESP_OK){
        OLOG_ERROR("Blufi controller init fail: %s", esp_err_to_name(ret));
        return ESP_FAIL;
    }
    static esp_blufi_callbacks_t blufi_callbacks = {
        .event_cb = blufi_event_callback,
        .negotiate_data_handler = blufi_dh_negotiate_data_handler,
        .encrypt_func = blufi_aes_encrypt,
        .decrypt_func = blufi_aes_decrypt,
        .checksum_func = blufi_crc_checksum,
    };

    ret = esp_blufi_host_and_cb_init(&blufi_callbacks);

    if (ret != ESP_OK) {
        OLOG_ERROR("Blufi init fail: %s", esp_err_to_name(ret));
        return ESP_FAIL;
    }
    OLOG_INFO("Blufi init successful, version %04x", esp_blufi_get_version());
    gl_ble_is_open = true;

    if (facory_fpc_task_handle == NULL) {
        _fpc_queue = xQueueCreate(5, sizeof(uint8_t[3]));
        xTaskCreate(facory_fpc_task,"facory_fpc_task",4*1024,NULL,7,&facory_fpc_task_handle);
    }
    return ESP_OK;
}


esp_err_t app_blufi_close(void) {
    if (!gl_ble_is_open) {
        return ESP_FAIL;
    }

    if (gl_ble_is_connected) {
        esp_blufi_disconnect();
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    esp_err_t ret = esp_blufi_host_deinit();
    if (ret != ESP_OK) {
        OLOG_ERROR("esp_blufi_host_deinit failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ret = esp_blufi_controller_deinit();
    if (ret != ESP_OK) {
        OLOG_ERROR("esp_blufi_controller_deinit failed: %s", esp_err_to_name(ret));
        return ret;
    }

    OLOG_INFO("BluFi deinitialized successfully");
    gl_ble_is_open = false;
    return ESP_OK;
}

#include "logo_led.h"
#include "app_ui.h"


static int delay_s_list_p = 0;

static void wifi_start_connect_user_callback() {//Action when the device starts connecting to Wi-Fi
    OLOG_WARN("wifi_start_connect_user_callback");

    delay_s_list_p = 0;

    logo_led_blink(COLOR_WHITE, 1000, 1000, -1, NULL);
    ui_show_gif(CONNECTING_GIF_PATH, true, CLEAR_AFTER_SHOW);
}

// static void wifi_connect_success_user_callback() {// Action when the device connects to Wi-Fi
//     OLOG_WARN("wifi_connect_success_user_callback");
//     logo_led_on(COLOR_WHITE);
//         // Save the current animation, if any, so it can resume afterward
//     bool need_resume = (!is_in_scene()) && is_showing_gif() && is_wifi_connected();
//     if ( need_resume ) {
//         ui_save_current_gif();
//     }
//     ui_show_gif(CONNECT_SUCCESS_GIF_PATH, false, NULL);

//     system_enter_online();
// }

static void wifi_disconnect_user_callback() {//Action when the device disconnects from Wi-Fi
    OLOG_WARN("wifi_disconnect_user_callback");
    
    delay_s_list_p = 0;

    logo_led_blink(COLOR_WHITE, 1000, 1000, -1, NULL);
    if (!is_in_scene()) {
        ui_show_gif(CONNECTING_GIF_PATH, true, CLEAR_AFTER_SHOW);
    }

    system_enter_offline();
}

// static void wifi_connect_fail_user_callback() {// Handle an incorrect Wi-Fi password
//     static uint32_t delay_s_list[] = {3,3,3,3,3,3,3,3,3,3,3,3,3,3,3,3,3,3,3,3,
//                                       10,10,10,30,
//                                       60,2*60,5*60};

//     static uint8_t delay_list_size = sizeof(delay_s_list)/sizeof(delay_s_list[0]);

//     OLOG_WARN("wifi_connect_fail_user_callback");
    
//     // Increase the delay with each retry
//     if (delay_s_list_p < delay_list_size) {
//         // Start BluFi after repeated reconnection failures
//         if (delay_s_list_p >= (delay_list_size / 2)) {
//             if (!gl_ble_is_open) {
//                 OLOG_ERROR("wrong password begin into blufi\n");
//                 app_blufi_open();
//             }
//             logo_led_blink(COLOR_WHITE, 1000, 1000, -1, NULL);
//             ui_show_gif(CONNECTING_GIF_PATH, true, CLEAR_AFTER_SHOW);
//         } else {
//             // Continue reconnecting
//             wifi_reconnect();
//             // Show the failure state
//             logo_led_on(COLOR_RED);
//             ui_show_gif(CONNECT_WIFI_FAIL_GIF_PATH, true, CLEAR_AFTER_SHOW);
//         }
//         vTaskDelay(pdMS_TO_TICKS(delay_s_list[delay_s_list_p] * 1000));
//         delay_s_list_p++;
//     }
// }

void app_net_connected(void){
    OLOG_WARN("app_net_connected");
    logo_led_on(COLOR_WHITE);
    // Save the current animation, if any, so it can resume afterward
    // bool need_resume = (!is_in_scene()) && is_showing_gif();
    // if ( need_resume ) {
    //     ui_save_current_gif();
    // }
    // ui_show_gif(CONNECT_SUCCESS_GIF_PATH, false, need_resume ? (ui_callback)ui_restore_saved_gif : NULL);
    system_enter_online();
    gl_net_is_connected = true;
}

void app_net_disconnected(void){
    gl_net_is_connected = false;
    if (gl_sta_connected)//Wi-Fi is connected but Internet access has dropped
    {
        logo_led_on(COLOR_RED);
    }
}
