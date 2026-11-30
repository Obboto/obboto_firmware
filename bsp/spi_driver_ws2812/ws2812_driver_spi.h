/*
 * @Date: 2024-12-03 10:08:16
 * @LastEditTime: 2024-12-31 16:05:06
 * @Description: Default file header. Set customMade in koroFileHeader (configuration at https://github.com/OBKoro1/koro1FileHeader/wiki/%E9%85%8D%E7%BD%AE)
 */
#pragma once

#include "led_strip.h"
#include "esp_err.h"

#define LED_CONTROL_GPIO_PIN 2  //GPIO used for MOSI
#define LED_CONTROL_COUNT 6      //Number of LEDs driven

// LED configuration structure
typedef struct {
    uint32_t gpio_pin;      // LED data pin
    uint32_t led_count;     // LED count
    uint8_t spi_host;       // SPI bus number
} ws2812_config_t;

// Function declarations
led_strip_handle_t configure_led(void);
esp_err_t ws2812_set_pixel(led_strip_handle_t strip, uint32_t index, uint8_t red, uint8_t green, uint8_t blue);
esp_err_t ws2812_refresh(led_strip_handle_t strip);
esp_err_t ws2812_clear(led_strip_handle_t strip);