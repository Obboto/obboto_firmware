#pragma once

#include "freertos/FreeRTOS.h"
#include "freertos/timers.h"
#include <stdbool.h>
#include "app_hmi.h"

#ifdef __cplusplus
extern "C" {
#endif

// Timer types
typedef enum {
    TIMER_PIR_COLLECT = 0,
    TIMER_RANDOM_DELAY,
    TIMER_COLLECT,
    TIMER_MQTT_RESPONSE,
    TIMER_CLOCK,
    TIMER_MAX
} timer_type_t;

// Timer command types
typedef enum {
    TIMER_CMD_START_COLLECT
} timer_cmd_type_t;

// Timer command message structure
typedef struct {
    timer_cmd_type_t cmd;
} timer_cmd_t;

// Timer states
typedef enum {
    TIMER_STATE_IDLE = 0,      // Idle
    TIMER_STATE_RUNNING,       // Running
    TIMER_STATE_STOPPED,       // Stopped
    TIMER_STATE_ERROR         // Error
} timer_state_t;

// Timer state information structure
typedef struct {
    timer_state_t state;           // Current state
    bool is_auto_reload;           // Whether the timer reloads automatically
} timer_status_t;

// Timer callback type
typedef void (*timer_callback_t)(TimerHandle_t timer);

// Delay ranges
typedef enum {
    DELAY_RANGE_1_3MIN,
    DELAY_RANGE_3_10MIN,
    DELAY_RANGE_3_5MIN,
    DELAY_RANGE_10_20MIN,
    DELAY_RANGE_5_20MIN,
    DELAY_RANGE_20_30MIN,
} random_delay_range_t;

// Initialize the timer module
void app_timer_init(void);

// Register a timer callback
bool app_timer_register_callback(timer_type_t timer_type, timer_callback_t callback);

// Start the timer of the specified type
void app_timer_start(timer_type_t timer_type);

// Stop the timer of the specified type
void app_timer_stop(timer_type_t timer_type);

// Start the random-delay timer (5-10 seconds)
void app_timer_start_random_delay(void);

// Check whether the timer is running
bool app_timer_is_active(timer_type_t timer_type);

// Get the timer state
timer_state_t app_timer_get_state(timer_type_t timer_type);

// Get detailed timer state information
bool app_timer_get_status(timer_type_t timer_type, timer_status_t* status);

// Reset the timer state
void app_timer_reset(timer_type_t timer_type);

// Declare the timer state update function
void update_timer_status(timer_type_t timer_type, timer_state_t state);

/*
* Set a random delay based on the PIR interaction level and trigger count
* @param level: PIR interaction level
* @param pir_count: Number of PIR triggers
*/
void app_timer_start_random_delay_with_range(pir_interaction_level_t level, uint8_t pir_count);

// Function declaration
void app_timer_start_clock_with_random_period(uint32_t min_ms, uint32_t max_ms);

// Function declaration
void app_timer_start_clock(uint32_t period_ms);

#ifdef __cplusplus
}
#endif
