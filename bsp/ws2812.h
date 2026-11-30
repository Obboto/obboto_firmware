#pragma once
#include <stdint.h>
#include "obboto_bsp_config.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t ws2812_init(int factory_version);

void ws2812_screen_clear(uint8_t color[3]);
void ws2812_screen_paint(const uint8_t *frame);
void ws2812_screen_set_brightness(uint8_t brightness);
uint8_t ws2812_screen_get_brightness(void);

void ws2812_logo_clear(uint8_t color[3]);
void ws2812_logo_set_brightness(uint8_t brightness);
uint8_t ws2812_logo_get_brightness(void);
void ws2812_logo_set_pixel(uint32_t index, uint8_t color[3]);

#ifdef __cplusplus
}
#endif
