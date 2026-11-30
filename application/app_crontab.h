#pragma once
#include <time.h>
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    CRONTAB_REPEAT_NONE = 0,
    CRONTAB_REPEAT_DAILY,
    CRONTAB_REPEAT_WEEKLY,
    CRONTAB_REPEAT_MONTHLY,
    CRONTAB_REPEAT_YEARLY,
} CrontabRepeatType_t;

typedef struct {
    char gif_path[64];
    char music_path[64];
    bool repeat;
} CrontabTaskInfo_t;

typedef struct {
    bool enable;
    time_t start_time;
    time_t end_time;
    CrontabRepeatType_t repeat_type;
    CrontabTaskInfo_t task;
} CrontabInfo_t;


void app_crontab_init(void);
int app_crontab_add(CrontabInfo_t *info);
bool app_crontab_delete(uint8_t index);
