#pragma once
#include "esp_err.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t app_wifi_init(void);
void app_wifi_connect(void);
bool is_wifi_connected(void);
bool is_net_connected(void);

esp_err_t app_blufi_open(void);
esp_err_t app_blufi_close(void);
bool is_blufi_connected(void);

void app_net_connected(void);
void app_net_disconnected(void);

#ifdef __cplusplus
}
#endif
