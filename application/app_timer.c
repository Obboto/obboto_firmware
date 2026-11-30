#include "app_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/timers.h"
#include "esp_log.h"
#include "esp_random.h"
#include <string.h>
#include "olog.h"
#include "app_behavior.h"
#include "app_hmi.h"

// Timer handles
static TimerHandle_t timers[TIMER_MAX] = {NULL};

// Timer callbacks
static timer_callback_t timer_callbacks[TIMER_MAX] = {NULL};

// Timer states
static timer_status_t timer_status[TIMER_MAX];

// Timer configuration
static const struct {
    const char *name;
    uint32_t period_ms;
    bool auto_reload;
} timer_configs[TIMER_MAX] = {
    [TIMER_PIR_COLLECT] = {
        .name = "pir_collect_timer",
        .period_ms = 60 * 60 * 1000,  // 60 minutes
        .auto_reload = false
    },
    [TIMER_RANDOM_DELAY] = {
        .name = "random_delay_timer",
        .period_ms = 3000,
        .auto_reload = false
    },
    [TIMER_COLLECT] = {
        .name = "collect_timer",
        .period_ms = 1000,
        .auto_reload = false
    },
    [TIMER_MQTT_RESPONSE] = {
        .name = "mqtt_response_timer",
        .period_ms = 5000,
        .auto_reload = false
    },
    [TIMER_CLOCK] = {
        .name = "clock_timer",
        .period_ms = 1000,  
        .auto_reload = true
    }
};

// Update the timer state
void update_timer_status(timer_type_t timer_type, timer_state_t state) {
    if (timer_type < TIMER_MAX) {
        timer_status[timer_type].state = state;
    }
}

// Change the timer callback
static void timer_callback(TimerHandle_t timer) {
    timer_type_t timer_type = (timer_type_t)pvTimerGetTimerID(timer);
    
    switch (timer_type) {
        case TIMER_PIR_COLLECT:
        case TIMER_RANDOM_DELAY:
        case TIMER_COLLECT:
        case TIMER_MQTT_RESPONSE:
        case TIMER_CLOCK:  
            if (timer_callbacks[timer_type]) {
                timer_callbacks[timer_type](timer);
            }
            break;
        default:
            break;
    }
}

// Initialize the timers
void app_timer_init(void) {
    // Create all timers
    for (int i = 0; i < TIMER_MAX; i++) {
        timers[i] = xTimerCreate(
            timer_configs[i].name,
            pdMS_TO_TICKS(timer_configs[i].period_ms),
            timer_configs[i].auto_reload,
            (void *)i,
            timer_callback
        );
        
        if (timers[i] == NULL) {
            OLOG_INFO("Failed to create timer %s", timer_configs[i].name);
        }
        
        // Initialize the state
        timer_status[i].state = TIMER_STATE_IDLE;
        timer_status[i].is_auto_reload = timer_configs[i].auto_reload;
    }
}

// Register the callback
bool app_timer_register_callback(timer_type_t timer_type, timer_callback_t callback) {
    if (timer_type >= TIMER_MAX || callback == NULL) {
        return false;
    }
    
    timer_callbacks[timer_type] = callback;
    return true;
}

void app_timer_start(timer_type_t timer_type) {
    if (timer_type < TIMER_MAX && timers[timer_type]) {
        if (xTimerStart(timers[timer_type], 0) == pdPASS) {
            update_timer_status(timer_type, TIMER_STATE_RUNNING);
        } else {
        }
    }
}

void app_timer_stop(timer_type_t timer_type) {
    if (timer_type < TIMER_MAX && timers[timer_type]) {
        if (xTimerStop(timers[timer_type], 0) == pdPASS) {
            update_timer_status(timer_type, TIMER_STATE_STOPPED);
        }
    }
}
//Set a random delay based on the PIR interaction level and trigger count
void app_timer_start_random_delay_with_range(pir_interaction_level_t level, uint8_t pir_count) {
    if (timers[TIMER_RANDOM_DELAY]) {
        uint32_t min_delay, max_delay, random_delay;
        switch(level) {
            case PIR_LEVEL_LOW:
                if (pir_count < 5) {
                    min_delay = 5 * 60 * 1000;   // 5 minutes
                    max_delay = 20 * 60 * 1000;  // 20 minutes
                } else {
                    min_delay = 20 * 60 * 1000;  // 20 minutes
                    max_delay = 30 * 60 * 1000;  // 30 minutes
                }
                break;
            case PIR_LEVEL_MEDIUM:
                if (pir_count < 5) {
                    min_delay = 3 * 60 * 1000;   // 3 minutes
                    max_delay = 5 * 60 * 1000;  // 5 minutes
                } else {
                    min_delay = 10 * 60 * 1000;  // 10 minutes
                    max_delay = 20 * 60 * 1000;  // 20 minutes
                }
                break;
            case PIR_LEVEL_HIGH:
                if (pir_count < 5) {
                    min_delay = 1 * 60 * 1000;   // 1 minute
                    max_delay = 3 * 60 * 1000;  // 3 minutes
                }else{
                    min_delay = 3 * 60 * 1000;  // 3 minutes
                    max_delay = 10 * 60 * 1000;  // 10 minutes
                }
                break;
        }
        random_delay = (esp_random() % (max_delay - min_delay)) + min_delay;
        OLOG_INFO("开始设置随机延时定时器，PIR交互等级：%d, PIR次数：%d, 延时时间：%d ms (%.1f分钟)", 
                  level, pir_count, random_delay, random_delay/60000.0f);
        
        app_hmi_set_delay_state(true);
        xTimerChangePeriod(timers[TIMER_RANDOM_DELAY], pdMS_TO_TICKS(random_delay), 0);
        if (xTimerStart(timers[TIMER_RANDOM_DELAY], 0) == pdPASS) {
            update_timer_status(TIMER_RANDOM_DELAY, TIMER_STATE_RUNNING);
        }
    }
}

bool app_timer_is_active(timer_type_t timer_type) {
    if (timer_type < TIMER_MAX && timers[timer_type]) {
        return timer_status[timer_type].state == TIMER_STATE_RUNNING;
    }
    return false;
}

timer_state_t app_timer_get_state(timer_type_t timer_type) {
    if (timer_type >= TIMER_MAX) {
        return TIMER_STATE_ERROR;
    }
    
    update_timer_status(timer_type, TIMER_STATE_RUNNING);
    return timer_status[timer_type].state;
}

bool app_timer_get_status(timer_type_t timer_type, timer_status_t* status) {
    if (timer_type >= TIMER_MAX || status == NULL) {
        return false;
    }
    
    update_timer_status(timer_type, TIMER_STATE_RUNNING);
    memcpy(status, &timer_status[timer_type], sizeof(timer_status_t));
    return true;
}

void app_timer_reset(timer_type_t timer_type) {
    if (timer_type >= TIMER_MAX || timers[timer_type] == NULL) {
        return;
    }
    
    // Stop the timer
    xTimerStop(timers[timer_type], portMAX_DELAY);
    
    // Reset the state
    memset(&timer_status[timer_type], 0, sizeof(timer_status_t));
    timer_status[timer_type].state = TIMER_STATE_IDLE;
    timer_status[timer_type].is_auto_reload = timer_configs[timer_type].auto_reload;
    
    OLOG_INFO("重置定时器: %s\n", timer_configs[timer_type].name);
}

