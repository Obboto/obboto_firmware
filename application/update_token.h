#pragma once
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

const char* topic_2_url(const char *topic);
esp_err_t update_token(void);
const char *get_token(void);
const char *get_http_version(void);
void set_http_version(const char *ver);
void creat_token_timer(void);

#ifdef __cplusplus
}
#endif