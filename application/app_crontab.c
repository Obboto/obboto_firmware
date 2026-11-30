#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/timers.h"
#include <time.h>
#include "app_ui.h"
#include "update_weather.h"
#include "system_manage.h"
#include "app_crontab.h"
#include "app_ui.h"
#include "app_music.h"
#include "olog.h"

#define CRONTAB_TASK_MAX        10

static CrontabInfo_t _infos[CRONTAB_TASK_MAX];
static TimerHandle_t _timer_handle;

static bool _is_crontab_time_up(time_t current_time, time_t target_time, CrontabRepeatType_t repeat_type) {
    // printf(">> %ld, %ld\n", (uint32_t)current_time, (uint32_t)target_time);

    if (current_time < target_time) {
        return false;
    }
    struct tm *current_tm = localtime(&current_time);
    struct tm *target_tm = localtime(&target_time);
    switch (repeat_type) {
        case CRONTAB_REPEAT_NONE:
            return current_time == target_time;
        case CRONTAB_REPEAT_DAILY:
            return current_tm->tm_hour == target_tm->tm_hour &&
                   current_tm->tm_min == target_tm->tm_min &&
                   current_tm->tm_sec == target_tm->tm_sec;
        case CRONTAB_REPEAT_WEEKLY:
            return current_tm->tm_wday == target_tm->tm_wday &&
                   current_tm->tm_hour == target_tm->tm_hour &&
                   current_tm->tm_min == target_tm->tm_min &&
                   current_tm->tm_sec == target_tm->tm_sec;
        case CRONTAB_REPEAT_MONTHLY:
            return current_tm->tm_mday == target_tm->tm_mday &&
                   current_tm->tm_hour == target_tm->tm_hour &&
                   current_tm->tm_min == target_tm->tm_min &&
                   current_tm->tm_sec == target_tm->tm_sec;
        case CRONTAB_REPEAT_YEARLY:
            return current_tm->tm_mon == target_tm->tm_mon &&
                   current_tm->tm_mday == target_tm->tm_mday &&
                   current_tm->tm_hour == target_tm->tm_hour &&
                   current_tm->tm_min == target_tm->tm_min &&
                   current_tm->tm_sec == target_tm->tm_sec;
        default:
            return false;
    }
}

static void _per_sec_timer_cb(TimerHandle_t xTimer) {
    time_t current_time = time(NULL);
    
    // show clock and weather
    if (!is_showing_gif()) {
        static bool _flag = false;
        struct tm *local_time = localtime(&current_time);
        weather_info_t *weather_info = get_weather_info();
        char buffer[48];
        if (_flag) {
            snprintf(buffer, sizeof(buffer), "/%c%c*   %02d:%02d%8s", weather_info->curr_temp[0], weather_info->curr_temp[1], local_time->tm_hour, local_time->tm_min, weather_info->weather);
        } else {
            snprintf(buffer, sizeof(buffer), "/%c%c*   %02d %02d%8s", weather_info->curr_temp[0], weather_info->curr_temp[1], local_time->tm_hour, local_time->tm_min, weather_info->weather);
        }
        // printf("%s\n", buffer);
        _flag = !_flag;
        ui_clear_string();
        ui_show_string(0, 0, buffer, COLOR_WHITE, FONT_1206);
        ui_enable_string();
        ui_flush();
    }

    // check crontab
    for (int i = 0; i < CRONTAB_TASK_MAX; i++) {
        if (_infos[i].enable == true) {
            if (_is_crontab_time_up(current_time, _infos[i].start_time, _infos[i].repeat_type)) {
                // start time 
                OLOG_WARN("corntab %d start time up", i);
                if (strlen(_infos[i].task.gif_path) > 5) {
                    ui_show_gif(_infos[i].task.gif_path, _infos[i].task.repeat, CLEAR_AFTER_SHOW);
                }
                if (strlen(_infos[i].task.music_path) > 5) {
                    app_music_play(_infos[i].task.music_path, _infos[i].task.repeat, NULL);
                }
            } else if (_is_crontab_time_up(current_time, _infos[i].end_time, _infos[i].repeat_type)) {
                // end time
                OLOG_WARN("corntab %d end time up", i);
                ui_clear();
                app_music_stop();
            }
        }
    }
}

void app_crontab_print(CrontabInfo_t *info) {
#define _PRINT(field) printf( #field ": %d\n", (uint32_t)info->field)
    _PRINT(enable);
    _PRINT(start_time);
    _PRINT(end_time);
    _PRINT(repeat_type);
    printf("task.gif_path: %s\n", info->task.gif_path);
    printf("task.music_path: %s\n", info->task.music_path);
    _PRINT(task.repeat);
#undef _PRINT
}

int app_crontab_add(CrontabInfo_t *info) {
    app_crontab_print(info);
    if (info->end_time <= info->start_time) {
        OLOG_ERROR("end time error");
        return -1;
    }
    for (int i = 0; i < CRONTAB_TASK_MAX; i++) {
        if (_infos[i].enable != true) {
            char buffer[20];
            memset(buffer, '\0', sizeof(buffer));
            snprintf(buffer, sizeof(buffer), "corontab_%d", i);
            set_user_data_by_key(buffer, info, sizeof(CrontabInfo_t));
            // memcpy(_infos[i], info, sizeof(CrontabInfo_t));
            int len;
            get_user_data_by_key(buffer, &_infos[i], &len);
            OLOG_INFO("-- insert %s", buffer);
            app_crontab_print(&_infos[i]);
            return i;
        }
    }
    return -1;
}

bool app_crontab_delete(uint8_t index) {
    if (index < CRONTAB_TASK_MAX) {
        _infos[index].enable = false;
        _infos[index].start_time = 0;
        _infos[index].end_time = 0;
        _infos[index].repeat_type = CRONTAB_REPEAT_NONE;
        _infos[index].task.repeat = false;
        memset(_infos[index].task.gif_path, '\0', sizeof( _infos[index].task.gif_path));
        memset(_infos[index].task.music_path, '\0', sizeof( _infos[index].task.music_path));
        
        char buffer[20];
        memset(buffer, '\0', sizeof(buffer));
        snprintf(buffer, sizeof(buffer), "corontab_%d", index);
        set_user_data_by_key(buffer, &_infos[index], sizeof(CrontabInfo_t));
        return true;
    }
    return false;
}

void app_crontab_init(void) {

    OLOG_INFO("crontab init...");
    for (int i = 0; i < CRONTAB_TASK_MAX; i++) {
        _infos[i].enable = false;
        _infos[i].start_time = 0;
        _infos[i].end_time = 0;
        _infos[i].repeat_type = CRONTAB_REPEAT_NONE;
        _infos[i].task.repeat = false;
        memset(_infos[i].task.gif_path, '\0', sizeof( _infos[i].task.gif_path));
        memset(_infos[i].task.music_path, '\0', sizeof( _infos[i].task.music_path));
    }

    char buffer[20];
    for (int i = 0; i < CRONTAB_TASK_MAX; i++) {
        uint32_t len = 0;
        memset(buffer, '\0', sizeof(buffer));
        snprintf(buffer, sizeof(buffer), "corontab_%d", i);
        if (get_user_data_by_key(buffer, &_infos[i], &len) != ESP_OK) {
            _infos[i].enable = false;
            set_user_data_by_key(buffer, &_infos[i], sizeof(CrontabInfo_t));
        }
        OLOG_INFO("---[crontab_%d]---", i);
        app_crontab_print(&_infos[i]);
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    _timer_handle = xTimerCreate("crontab", pdMS_TO_TICKS(1000), pdTRUE, NULL, _per_sec_timer_cb);
    xTimerStart(_timer_handle, portMAX_DELAY);

    OLOG_INFO("app_crontab_init succ");
}