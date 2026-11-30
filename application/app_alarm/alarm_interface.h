#pragma once

#ifdef __cplusplus
extern "C" {
#endif

void alarm_start(void);

bool add_alarm(int pre_trigger_time_min , int trigger_time_min);
bool del_alarm(int trigger_time_min);

bool app_alarm_AddAlarm(int pre_trigger_time,int trigger_time, int volume, int repeat_days,const char *trigger_music,bool enable_snooze);
bool app_alarm_DelAlarm(int trigger_time_min);
bool app_alarm_DelAlarm_all(void);

void show_alarm(void);

bool alarm_send_tap_evnet(int taps);

#ifdef __cplusplus
}
#endif