#pragma once
#include "esp_err.h"

typedef struct {
    char city[32];
    char curr_temp[8];
    char min_temp[8];
    char max_temp[8];
    char feels_like[8];
    char humidity[8];
    char weather[32];
} weather_info_t;

const weather_info_t *get_weather_info(void);
esp_err_t update_weather(void);
void print_weather_info(void);
