#include "./alarm_interface.h"
#include "./app_alarm.h"

extern "C" {

void alarm_start(void) {
    app_alarm::get_instance().start();
}

bool add_alarm(int pre_trigger_time_min , int trigger_time_min) {
    return app_alarm::get_instance().add_alarm(std::make_shared<AlarmItem> (pre_trigger_time_min,trigger_time_min));
}

bool del_alarm(int trigger_time_min) {
    return app_alarm::get_instance().delete_alarm(trigger_time_min);
}

bool app_alarm_AddAlarm(int pre_trigger_time,int trigger_time, int volume, int repeat_days,const char *trigger_music,bool enable_snooze) {
    return app_alarm::get_instance().add_alarm(std::make_shared<AlarmItem> (pre_trigger_time,trigger_time,volume, repeat_days,trigger_music,enable_snooze));
}

bool app_alarm_DelAlarm(int trigger_time_min) {
    return app_alarm::get_instance().delete_alarm(trigger_time_min);
}

bool app_alarm_DelAlarm_all(void) {
    return app_alarm::get_instance().delete_alarm_all();
}

void show_alarm(void) {
    app_alarm::get_instance().show_alarm();
}

bool alarm_send_tap_evnet(int taps) {    
    return app_alarm::get_instance().alarm_send_tap_evnet(taps);
}

}