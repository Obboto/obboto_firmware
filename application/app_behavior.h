#ifndef APP_BEHAVIOR_H
#define APP_BEHAVIOR_H

#include <stdint.h>

/**
 * @brief Behavior types by time slot
 */
typedef enum {
    BEHAVIOR_MORNING_WAKEUP = 0,    // Morning wake-up time (06:00-09:00)
    BEHAVIOR_MORNING_WORK,          // Morning work hours (09:00-12:00)
    BEHAVIOR_LUNCH_TIME,            // Lunch time (12:00-14:00)
    BEHAVIOR_AFTERNOON_WORK,        // Afternoon work hours (14:00-18:00)
    BEHAVIOR_DINNER_TIME,           // Dinner time (18:00-22:00)
    BEHAVIOR_EVENING_REST,          // Bedtime (22:00-06:00)
    BEHAVIOR_TYPE_MAX
} behavior_type_t;

/**
 * @brief Initialize the behavior module
 */
void app_behavior_init(void);

/**
 * @brief Get the behavior type for the current time
 * @return Current behavior type
 */
behavior_type_t app_behavior_get_current_type(void);

/**
 * @brief Get the behavior type for the specified time
 * @param hour Hour (0-23)
 * @param minute Minute (0-59)
 * @return Behavior type for the specified time
 */
behavior_type_t app_behavior_get_type_by_time(uint8_t hour, uint8_t minute);

#endif // APP_BEHAVIOR_H
