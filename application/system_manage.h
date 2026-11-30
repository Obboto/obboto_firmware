#pragma once
#include "esp_err.h"
#include <time.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char device_id[64];
    char product_id[64];
    char aes_secret[64];
    char sn[64];
} device_info_t;

const device_info_t* get_device_info(void);
const char* get_device_mqtt_url(void);
const char* get_server_url(void);
uint32_t get_device_mqtt_port(void);

esp_err_t get_user_data_by_key(const char *key, void *out, uint32_t *out_len);
esp_err_t set_user_data_by_key(const char *key, void *in, uint32_t in_len);
esp_err_t set_factory_config(char *config_buff, uint32_t config_len);

int system_init(int factory_version);
time_t get_system_time_ms(void);

void system_enter_offline(void);
void system_enter_online(void);
bool is_system_online(void);

void set_system_time(time_t timestamp_ms, const char *timezone);




#ifdef __cplusplus
}
#endif