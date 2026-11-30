#pragma once
#include "app_ui.h"

#ifdef __cplusplus
extern "C" {
#endif

void logo_led_on(color_t color);
void logo_led_off(void);
void logo_led_blink(color_t color, int on_period_ms, int off_period_ms, int loop, void *callback);
void logo_led_init(void);
/**
 * @brief Configure the rainbow chase effect
 * 
 * @param speed Chase speed (1-10). Higher values move more slowly.
 * @param direction Chase direction (0 = forward, 1 = reverse)
 */
void logo_led_flow_rainbow(uint8_t speed, uint8_t direction);

/**
 * @brief Stop the rainbow chase effect
 */
void logo_led_flow_stop(void);

#ifdef __cplusplus
}
#endif


