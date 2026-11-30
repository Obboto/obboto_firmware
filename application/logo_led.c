// Lighting modes
// 1. Uniform lighting
// 2. Animated effects, including breathing and rainbow patterns

#include "logo_led.h"
#include "mod_led.h"
#include "obboto_bsp_config.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/timers.h"
#include "ws2812.h"
#include "olog.h"
#include "esp_log.h"
// Define TAG at the top of the file if needed
static const char *TAG = "LOGO_LED";

static led_obj_t _led_obj;
static uint8_t _led_color[3] = {0};
static TimerHandle_t _timer_handle;

static uint8_t _flow_mode = 0;       // 0 = off, 1 = rainbow chase
static uint8_t _flow_speed = 5;      // Rainbow chase speed. Higher values move more slowly.
static uint8_t _flow_counter = 0;    // Counter for controlling the speed
static uint8_t _hue = 0;           // Hue
static uint8_t _offset = 0;         // Position offset
static uint8_t _brightness = 255;   // Raise brightness to 200 (range 0-255)
#define FLOW_DELAY_TICKS 2          // Smaller speed values make the chase faster
static uint8_t _flow_direction = 0;  // 0 = forward, 1 = reverse

static void hsv2rgb(uint16_t h, uint8_t s, uint8_t v, uint8_t *r, uint8_t *g, uint8_t *b) {
    uint8_t region, remainder, p, q, t;

    if (s == 0) {
        *r = *g = *b = v;
        return;
    }

    region = h / 60;
    remainder = (h - (region * 60)) * 6; 

    p = (v * (255 - s)) >> 8;
    q = (v * (255 - ((s * remainder) >> 8))) >> 8;
    t = (v * (255 - ((s * (255 - remainder)) >> 8))) >> 8;

    switch (region) {
        case 0:
            *r = v; *g = t; *b = p;
            break;
        case 1:
            *r = q; *g = v; *b = p;
            break;
        case 2:
            *r = p; *g = v; *b = t;
            break;
        case 3:
            *r = p; *g = q; *b = v;
            break;
        case 4:
            *r = t; *g = p; *b = v;
            break;
        default:
            *r = v; *g = p; *b = q;
            break;
    }
}

static void _led_on(void *arg) {
    ws2812_logo_clear(_led_color);
    // printf("on %d, %d, %d\n", _led_color[0], _led_color[1], _led_color[2]);
}

static void _led_off(void *arg) {
    uint8_t color[3] = {0, 0, 0};
    ws2812_logo_clear(color);
    
    // printf("off\n");
}

void logo_led_on(color_t color) {
    translate_color(color, _led_color);
    led_stop(&_led_obj);
    led_on(&_led_obj);
}

void logo_led_off(void) {
    led_stop(&_led_obj);
    led_off(&_led_obj);
}

void logo_led_blink(color_t color, int on_period_ms, int off_period_ms, int loop, void *callback) {
    translate_color(color, _led_color);
    led_set_mode(&_led_obj, loop, on_period_ms, off_period_ms, callback);
    led_start(&_led_obj);
}

// 100 ms
static void _logo_led_timer_cb(TimerHandle_t xTimer) {
    // Existing blink handling
    led_tick(LED_TICK_INTERVAL);
    
    // Rainbow chase handling
    if (_flow_mode == 1) {
        // Update more often by removing the counter
        // _flow_counter++;
        // if (_flow_counter >= _flow_speed) {
        //     _flow_counter = 0;
            
        // Update each LED with a smoother color gradient
        for (int i = 0; i < LOGO_LED_AMOUNT; i++) {
            // Adjust the index for the selected direction
            int led_idx = _flow_direction ? (LOGO_LED_AMOUNT - 1 - i) : i;
            
            // Use a smaller hue offset for smoother transitions
            uint16_t current_hue = (_hue + (led_idx * 20 + _offset) % 360) % 360;
            
            uint8_t r, g, b;
            // Use maximum saturation for vivid colors
            hsv2rgb(current_hue, 255, _brightness, &r, &g, &b);
            
            // Set the LED color
            uint8_t color[3] = {r, g, b};
            ws2812_logo_set_pixel(i, color);
        }
        
        // Change hue and position gradually for smoother motion
        _hue = (_hue + 3) % 360;       // Smaller hue increment
        _offset = (_offset + 10) % 360; // Moderate position increment
    }
}

void logo_led_init(void) {
    led_create(&_led_obj, _led_on, _led_off, NULL);
    logo_led_off();

    _timer_handle = xTimerCreate("logo_led", pdMS_TO_TICKS(LED_TICK_INTERVAL), pdTRUE, NULL, _logo_led_timer_cb);
    xTimerStart(_timer_handle, portMAX_DELAY);
}

// Update the rainbow chase start function
void logo_led_flow_rainbow(uint8_t speed, uint8_t direction) {
    // Stop the other LED effects
    led_stop(&_led_obj);
    led_off(&_led_obj);
    
    // Select the rainbow chase mode
    _flow_mode = 1;
    // Let the animation run continuously without speed or _flow_counter
    _flow_speed = 1;
    _flow_direction = direction ? 1 : 0;
    
    // Reset the parameters
    _hue = 0;
    _offset = 0;
    _flow_counter = 0;
    
    // Set maximum brightness
    _brightness = 255;
    
    ESP_LOGI(TAG, "Super smooth rainbow flow started: direction=%d", _flow_direction);
}

void logo_led_flow_stop(void) {
    logo_led_off();
    _flow_mode = 0;
}





