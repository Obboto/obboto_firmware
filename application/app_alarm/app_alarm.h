#pragma once

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "freertos/timers.h"
#include <sys/stat.h>

#include <list>
#include <memory>
#include <cstring>

#define ALARM_CONFIG_FILE_PATH "/sdcard/sys/app/alarm/config.cfg"

typedef enum {
	Sunday     = 0b00000001,
	Monday     = 0b00000010,
	Tuesday    = 0b00000100,
	Wednesday  = 0b00001000,
	Thursday   = 0b00010000,
	Friday     = 0b00100000,
	Saturday   = 0b01000000,
}weekdays_e;


class AlarmItem
{
	friend class app_alarm;  // Grant app_alarm access to private members
private:
	bool enable = true;
	int pre_trigger_time = -1;
	int trigger_time = -1;
	bool enable_snooze = false;
	int snooze_time = -1;
	int volume = 15;
	char trigger_music[64] = "/sdcard/music/clock/Energetic Buzz.mp3";
	int repeat_days = 0xFF;
public:
	AlarmItem() = delete;
	AlarmItem(int pre_trigger_time,int trigger_time) :pre_trigger_time(pre_trigger_time) , trigger_time(trigger_time) {};
	AlarmItem(int pre_trigger_time,int trigger_time, int volume, int repeat_days,const char *trigger_music ) 
		: pre_trigger_time(pre_trigger_time) , trigger_time(trigger_time) 
		, volume(volume) , repeat_days(repeat_days)
		{ snprintf(this->trigger_music,sizeof(this->trigger_music),"%s",trigger_music); };

	AlarmItem(int pre_trigger_time,int trigger_time, int volume, int repeat_days,const char *trigger_music,bool enable_snooze) 
		: pre_trigger_time(pre_trigger_time) , trigger_time(trigger_time) 
		, volume(volume) , repeat_days(repeat_days)
		, enable_snooze(enable_snooze)
		{ snprintf(this->trigger_music,sizeof(this->trigger_music),"%s",trigger_music); };

	~AlarmItem(){};

	bool is_enable(){ return enable; }
	void set_enable(bool status) { enable = status; }
	int get_trigger_time(){ return trigger_time; }
	int get_pre_trigger_time(){ return pre_trigger_time; }
	int get_snooze_time(){ return this->snooze_time; }
	void set_snooze_time(int snooze_time){ this->snooze_time = snooze_time; }
	bool is_enable_snooze(){ return enable_snooze; }
	const char *get_trigger_music(){ return trigger_music; }
	int get_trigger_volume(){ return volume; }

	void set_day(weekdays_e day , bool enable){ 
		if(Monday <= day && day <= Sunday) {
			if (enable) {
				repeat_days |= day;
			}else{
				repeat_days &= ~day;
			}
			
		}
	}

	bool is_today(int day){ 
		// tm_wday: 0~6
		return (repeat_days & (0x01 << day)) != 0;
	}
};

typedef enum {
	None = 0,
	PreTrigger,
	Trigger,
	Snooze,
	OverTime,
	SingalTrigger,
	DoubleTrigger,
}alarm_event_e;

typedef struct {
    alarm_event_e event;
	std::weak_ptr<AlarmItem> alarm_ptr;
} alarm_event_t;

class app_alarm
{
private:
	std::list<std::shared_ptr<AlarmItem>> alarm_list;

	app_alarm() { 
		mkdir("/sdcard/sys", 0777); 
		mkdir("/sdcard/sys/app", 0777); 
		mkdir("/sdcard/sys/app/alarm", 0777); 
		mkdir("/sdcard/sys/app/alarm/config", 0777);
		read_json(); 
	}
	~app_alarm() {}

	static QueueHandle_t event_queue;

	TaskHandle_t task_handle = NULL;
	static void app_task(void *param);
	TaskHandle_t event_task_handle = NULL;
	static void event_handle_task(void *param);

	char* build_json(void);//return heap mem
	void parse_json(const char *input);
	void read_json(void);
	void write_json(void);
public:
	static QueueHandle_t &get_event_queue(void){ return event_queue; }
	static app_alarm &get_instance(void){ static app_alarm instance; return instance; }

	void start(void);

	bool alarm_send_tap_evnet(int taps) {    
		alarm_event_t ev{None,std::shared_ptr<AlarmItem>()};
		ev.event = taps == 1 ? SingalTrigger : DoubleTrigger;
		return xQueueSend(event_queue,&ev,pdMS_TO_TICKS(100)) == pdTRUE;
	}
	
	bool add_alarm(const std::shared_ptr<AlarmItem>& new_alarm) {
		if (alarm_list.size() >= 10) {
			return false;
		}else {
			alarm_list.push_back(new_alarm);
			write_json();
			return true;
		}
	}

	bool delete_alarm(int trigger_time) {
		for(auto it = alarm_list.begin(); it != alarm_list.end(); ++it) {
			if ((*it)->get_trigger_time() == trigger_time) {
				alarm_list.erase(it);
				write_json();
				return true;
			}
		}
		return false;
	}

	bool delete_alarm_all(void);
	void show_alarm(void);
};
