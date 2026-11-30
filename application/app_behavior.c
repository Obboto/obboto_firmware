#include "app_behavior.h"
// #include "app_clock.h"
#include "esp_log.h"
#include "app_ui.h"
#include "olog.h"

static const char* TAG = "BEHAVIOR";

// Structure defining the behavior time slots used by p_ui
typedef struct {
    uint8_t start_hour;
    uint8_t start_minute;
    uint8_t end_hour;
    uint8_t end_minute;
} time_period_t;

// Default time slot configuration
static const time_period_t TIME_PERIODS[BEHAVIOR_TYPE_MAX] = {
    {6, 0, 9, 0},      // Morning wake-up time (06:00-09:00)
    {9, 0, 12, 0},     // Morning work hours (09:00-12:00)
    {12, 0, 14, 0},    // Lunch time (12:00-14:00)
    {14, 0, 18, 0},    // Afternoon work hours (14:00-18:00)
    {19, 0, 22, 0},    // Dinner time (19:00-22:00)
    {22, 0, 23, 59}    // Bedtime (22:00-23:59)
};

// Check whether the time falls within the specified slot
static bool _is_time_in_period(const time_period_t* period, uint8_t hour, uint8_t minute) {
    uint32_t current_min = hour * 60 + minute;
    uint32_t start_min = period->start_hour * 60 + period->start_minute;
    uint32_t end_min = period->end_hour * 60 + period->end_minute;
    return (current_min >= start_min && current_min <= end_min);
}

void app_behavior_init(void) {
    ESP_LOGI(TAG, "行为模块初始化完成");
}

behavior_type_t app_behavior_get_current_type(void) {
    time_t now;
    struct tm timeinfo;
    time(&now);
    localtime_r(&now, &timeinfo);

    uint32_t current_time_min = timeinfo.tm_hour * 60 + timeinfo.tm_min;
    uint8_t hour = current_time_min / 60;
    uint8_t minute = current_time_min % 60;
    
    return app_behavior_get_type_by_time(hour, minute);
}

behavior_type_t app_behavior_get_type_by_time(uint8_t hour, uint8_t minute) {
    if (hour >= 24 || minute >= 60) {
        ESP_LOGE(TAG, "时间参数无效: %02d:%02d", hour, minute);
        return BEHAVIOR_EVENING_REST;
    }
    
    // Search the time slots for a match
    for (int i = 0; i < BEHAVIOR_TYPE_MAX; i++) {
        if (_is_time_in_period(&TIME_PERIODS[i], hour, minute)) {
            return (behavior_type_t)i;
        }
    }
    
    // Handle gaps when no time slot matches
    if (hour >= 0 && hour < 6) {
        // Treat 00:00-06:00 as bedtime
        return BEHAVIOR_EVENING_REST;
    } else if (hour == 18) {
        // Treat 18:00-19:00 as dinner time
        return BEHAVIOR_DINNER_TIME;
    }
    
    // Return bedtime by default
    return BEHAVIOR_EVENING_REST;
}

void app_behavior_action(behavior_type_t behavior_type) {
    const char* folder_paths[] = {
        "/sdcard/cartoon/behavior/morning",    // BEHAVIOR_MORNING_WAKEUP
        "/sdcard/cartoon/behavior/forenoon",   // BEHAVIOR_MORNING_WORK
        "/sdcard/cartoon/behavior/noon",       // BEHAVIOR_LUNCH_TIME
        "/sdcard/cartoon/behavior/afternoon",  // BEHAVIOR_AFTERNOON_WORK
        "/sdcard/cartoon/behavior/dusk",       // BEHAVIOR_DINNER_TIME
        "/sdcard/cartoon/behavior/evening"     // BEHAVIOR_EVENING_REST
    };
    
    const char* action_names[] = {
        "早上起床动画", "上午工作动画", "午餐时间动画",
        "下午工作动画", "晚饭时间动画", "晚上睡前动画"
    };
    
    if (behavior_type >= BEHAVIOR_TYPE_MAX) {
        ESP_LOGI(TAG, "未知行为类型");
        return;
    }
    
    char *gif_path = app_file_management_get_random_file(folder_paths[behavior_type]);
    if (gif_path != NULL) {
        OLOG_INFO("%s: %s", action_names[behavior_type], gif_path);
        if (!is_in_scene()) {
            // if (app_show_time_is_enabled()) {
            //     app_show_time_pause();
            // }
            ui_show_gif(gif_path, false, ui_restore_saved_gif);
        }
    } else {
        OLOG_ERROR("获取%s失败，文件夹可能不存在", action_names[behavior_type]);
    }
}
    
