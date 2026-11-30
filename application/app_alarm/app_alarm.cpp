#include "./app_alarm.h"

#include "esp_heap_caps.h"
#include "cJSON.h"

#include "olog.h"
#include "app_scene.h"
#include "es8388.h"
#include "app_ui.h"
#include "app_ui_music.h"
#include "app_music.h"

//DevlopList
/*
//Done
Limit the number of snoozes
Handle alarm ringing timeouts
Handle recurring alarms
Reset daily
Persist alarms
Connect to the existing interface
Test and fix bugs
Replace logging calls
Resume the mode after an interruption
//ToDo
*/

#define LOG_ERROR OLOG_ERROR
#define LOG_DEBUG OLOG_DEBUG
#define LOG_INFO  OLOG_INFO

#define RING_OVERTIME 60   //Sec
#define SNOOZE_MAX_TIMES 1
#define SNOOZE_GAP_TIME 10 //Min

// Static member definitions
QueueHandle_t app_alarm::event_queue = NULL;

#define TASK_PRIORITY 5
#define TASK_STACK_SIZE 4*1024

static void pre_trigger_cb(void) {
	OLOG_INFO("pre_trigger_cb\n");
	app_ui_music_deinit();
	ui_show_gif("/sdcard/cartoon/states/sunrise.gif", false, CLEAR_AFTER_SHOW);
}

static void trigger_cb(const char * trigger_music,int trigger_volume) {
	OLOG_INFO("trigger_cb\n");
	app_ui_music_deinit();
    ui_clear();
    es8388_spkvol_set(trigger_volume);
    app_music_play(trigger_music, true, NULL);
}

static void snooze_cb(const char * trigger_music,int trigger_volume) {
	OLOG_INFO("snooze_cb\n");
    // music_play_list_pause();
    // ui_show_list_pause();
	app_ui_music_deinit();
    ui_clear();
    es8388_spkvol_set(trigger_volume);
    app_music_play(trigger_music, true, NULL);
}

static void close_snooze_cb(void) {
	OLOG_INFO("close_snooze_cb\n");
	app_music_stop();
	ui_clear();
}

static void close_cb(void) {
	OLOG_INFO("close_cb\n");
	app_music_stop();
	ui_show_gif("/sdcard/cartoon/states/clock_end.gif", false, NULL);
}

static void exit_cb(void) {
	OLOG_INFO("exit_cb\n");
	ui_clear();
	app_music_stop();
}

static int normorize_time(int input_time) {
	return input_time > 24*60 ? input_time-24*60 : input_time;
}

static void ring_gard_timer_cb(TimerHandle_t xTimer) {
	// app_music_stop();
	alarm_event_t ev{OverTime,std::weak_ptr<AlarmItem>()};
	xQueueSend(app_alarm::get_event_queue(),&ev,0);
}

static void timer_start(TimerHandle_t timer_handle) {
	if (timer_handle == NULL) {
		return;
	}
	if (xTimerIsTimerActive(timer_handle) == pdTRUE) {
		xTimerStop(timer_handle, portMAX_DELAY);
	}
	xTimerStart(timer_handle,pdMS_TO_TICKS(100));
}

static void timer_stop(TimerHandle_t timer_handle) {
	if (timer_handle == NULL) {
		return;
	}
	if (xTimerIsTimerActive(timer_handle) == pdTRUE) {
		xTimerStop(timer_handle, portMAX_DELAY);
	}
}

static bool showing_pretrigger_gif = false;

void app_alarm::event_handle_task(void *param) {
	alarm_event_t event;
	std::weak_ptr<AlarmItem> trigger_alarm;
	trigger_alarm.reset();
	TimerHandle_t ring_gard_timer = xTimerCreate("alarm_RingGard_timer", pdMS_TO_TICKS(RING_OVERTIME * 1000),pdFALSE, NULL, ring_gard_timer_cb);

	while (1) {
		std::shared_ptr<AlarmItem> ptr = nullptr;
		if (xQueueReceive(event_queue, &event, portMAX_DELAY) == pdTRUE) {
			showing_pretrigger_gif = false;
			switch (event.event)
			{
			case PreTrigger:
				ptr = trigger_alarm.lock();
				if (ptr != nullptr) {
					ptr->set_enable(false);
					ptr->set_snooze_time(-1);
					trigger_alarm.reset();
				}
				if(event.alarm_ptr.lock() != nullptr) {
					if(event.alarm_ptr.lock()->is_enable()) {
						set_in_scene(scene_alarm);
						pre_trigger_cb();
						showing_pretrigger_gif = true;
						trigger_alarm = event.alarm_ptr;
						break;
					}
				}
				break;
			case Trigger:
				ptr = trigger_alarm.lock();
				if (ptr != nullptr && ptr != event.alarm_ptr.lock()) {
					ptr->set_enable(false);
					ptr->set_snooze_time(-1);
					trigger_alarm.reset();
				}
				
				if (event.alarm_ptr.lock() != nullptr) {
					if (event.alarm_ptr.lock()->is_enable()) {
						set_in_scene(scene_alarm);
						trigger_alarm = event.alarm_ptr;
						trigger_cb(event.alarm_ptr.lock()->get_trigger_music(),event.alarm_ptr.lock()->get_trigger_volume());
						timer_start(ring_gard_timer);
					}
					break;
				}
				break;
			case Snooze:
				ptr = trigger_alarm.lock();
				if (ptr != nullptr) {
					if (ptr->is_enable()) {
						int gap_time;
						if (ptr->get_snooze_time() > ptr->get_trigger_time()) {
							gap_time = ptr->get_snooze_time() - ptr->get_trigger_time();
						}else {
							gap_time = 24*60-ptr->get_trigger_time() + ptr->get_snooze_time();
						}

						if (gap_time <= SNOOZE_MAX_TIMES*SNOOZE_GAP_TIME) {
							snooze_cb(ptr->get_trigger_music(),ptr->get_trigger_volume());
							ptr->set_snooze_time(normorize_time(ptr->get_trigger_time() + gap_time + SNOOZE_GAP_TIME));
							timer_start(ring_gard_timer);
							break;
						}else{
							ptr->set_enable(false);
							ptr->set_snooze_time(-1);
							OLOG_INFO("snooze overtime\n");
							timer_stop(ring_gard_timer); 
						}
					}
				}
				break;
			case OverTime:
				ptr = trigger_alarm.lock();
				if (ptr != nullptr && ptr->is_enable()) {
					if (ptr->is_enable_snooze()) {
						alarm_event_t ev{SingalTrigger,std::weak_ptr<AlarmItem>()};
						xQueueSend(app_alarm::get_event_queue(),&ev,0);
					}else {
						exit_cb();
						unset_in_scene();
						OLOG_INFO("OverTime exit\n");
						ptr->set_enable(false);
						trigger_alarm.reset();
					}
				}else{
					OLOG_INFO("OverTime\n");
				}
				break;
			case SingalTrigger:
				ptr = trigger_alarm.lock();
				if (ptr != nullptr) {
					if (ptr->is_enable() && ptr->is_enable_snooze()) {
						close_snooze_cb();
						timer_stop(ring_gard_timer);
					}
				}
				break;
			case DoubleTrigger:
				ptr = trigger_alarm.lock();
				if (ptr != nullptr) {
					if (ptr->is_enable()) {
						ptr->set_enable(false);
						ptr->set_snooze_time(-1);
						close_cb();
						timer_stop(ring_gard_timer);
						trigger_alarm.reset();
						unset_in_scene();
					}
				}
				break;
			default:
				break;
			}
		}
	}

	xTimerDelete(ring_gard_timer,pdMS_TO_TICKS(100));
	vTaskDelete(NULL);
}

void app_alarm::app_task(void *param) {	
	while (1) {
		time_t now;
		struct tm timeinfo;
		time(&now);
		localtime_r(&now, &timeinfo);

		int current_time_min = timeinfo.tm_hour*60 + timeinfo.tm_min;

		for (auto it : app_alarm::get_instance().alarm_list) {
			if (it->is_enable() && it->is_today(timeinfo.tm_wday)) {
				if (current_time_min == it->get_pre_trigger_time()) {
					alarm_event_t ev{PreTrigger,std::weak_ptr<AlarmItem>(it)};
					xQueueSend(event_queue,&ev,0);
				}else if(current_time_min == it->get_trigger_time()) {
					alarm_event_t ev{Trigger,std::weak_ptr<AlarmItem>(it)};
					xQueueSend(event_queue,&ev,0);
					if (it->is_enable_snooze()) {
						it->set_snooze_time(normorize_time(current_time_min + SNOOZE_GAP_TIME));
					}
				}else if(it->is_enable_snooze() && current_time_min == it->get_snooze_time()) {
					alarm_event_t ev{Snooze,std::weak_ptr<AlarmItem>(it)};
					xQueueSend(event_queue,&ev,0);
				}
			}
		}

		for (auto it : app_alarm::get_instance().alarm_list) {
			// Calculate the time elapsed since the alarm, accounting for midnight rollover
			int diff;
			if (it->get_pre_trigger_time() > 0) {
				diff = (current_time_min - it->get_pre_trigger_time() + 24*60) % (24*60); 
			}else{
				diff = (current_time_min - it->get_trigger_time() + 24*60) % (24*60); 
			}
			if (diff > 12*60) {
				it->set_enable(true);
			}
		}

		vTaskDelay(pdMS_TO_TICKS(60 * 1000));
	}
	vTaskDelete(NULL);
}

void app_alarm::start(void) {
	if (event_queue == NULL) {
		event_queue = xQueueCreate(4, sizeof(alarm_event_t));
	}
	if (task_handle == NULL) {
		xTaskCreate(app_task, "app_alarm", TASK_STACK_SIZE, NULL, TASK_PRIORITY, &task_handle);
	}
	if (event_task_handle == NULL) {
		xTaskCreate(event_handle_task, "alarm_event_handle", TASK_STACK_SIZE, NULL, TASK_PRIORITY, &event_task_handle);
	}	
}

bool app_alarm::delete_alarm_all(void) {
	alarm_list.clear();
	if (in_which_scene().front_mode == scene_alarm) {
		app_music_stop();
		unset_in_scene();
	}
	if (showing_pretrigger_gif == true) {
		ui_clear();
	}
	
	write_json();
	return true;
}

void app_alarm::show_alarm(void) {
	cJSON *array = cJSON_CreateArray();
	for(auto it : alarm_list) {
		cJSON *item = cJSON_CreateObject();
		cJSON_AddNumberToObject(item, "enable", (int)it->enable);
		cJSON_AddNumberToObject(item, "pre_trigger_time", it->pre_trigger_time);
		cJSON_AddNumberToObject(item, "trigger_time", it->trigger_time);
		cJSON_AddNumberToObject(item, "enable_snooze", (int)it->enable_snooze);
		cJSON_AddNumberToObject(item, "snooze_time", (int)it->snooze_time);
		cJSON_AddNumberToObject(item, "volume", it->volume);
		cJSON_AddStringToObject(item, "trigger_music", it->trigger_music);
		cJSON_AddNumberToObject(item, "repeat_days", it->repeat_days);
		cJSON_AddItemToArray(array, item);
	}
	// Convert to a string
	char *json_str = cJSON_Print(array);
	printf("%s\n", json_str);

	// Free the memory
	cJSON_Delete(array);
	free(json_str);
}

char* app_alarm::build_json(void) {//return heap mem
	cJSON *array = cJSON_CreateArray();
	for(auto it : alarm_list) {
		cJSON *item = cJSON_CreateObject();
		cJSON_AddNumberToObject(item, "trigger_time", it->trigger_time);
		cJSON_AddNumberToObject(item, "pre_trigger_time", it->pre_trigger_time);
		cJSON_AddNumberToObject(item, "volume", it->volume);
		cJSON_AddStringToObject(item, "trigger_music", it->trigger_music);
		cJSON_AddNumberToObject(item, "repeat_days", it->repeat_days);
		cJSON_AddNumberToObject(item, "enable_snooze", (int)it->enable_snooze);
		cJSON_AddItemToArray(array, item);
	}
	// Convert to a string
	char *json_str = cJSON_Print(array);

	// Free the memory
	cJSON_Delete(array);
	return json_str;
}

void app_alarm::parse_json(const char *input) {
	cJSON* root = cJSON_Parse(input);
	if (root == NULL) {
		OLOG_ERROR("JSON parse error\n");
		return;
	}

	if (!cJSON_IsArray(root)) {
		OLOG_ERROR("JSON root is not an array\n");
		cJSON_Delete(root);
		return;
	}

	// Clear the current alarm list
	alarm_list.clear();

	for (int i = 0; i < cJSON_GetArraySize(root); i++) {
		cJSON* item = cJSON_GetArrayItem(root, i);
		if (!cJSON_IsObject(item)) {
			continue;
		}

		cJSON* cjson_trigger_time = cJSON_GetObjectItem(item, "trigger_time");
		cJSON* cjson_pre_trigger_time = cJSON_GetObjectItem(item, "pre_trigger_time");
		cJSON* cjson_volume = cJSON_GetObjectItem(item, "volume");
		cJSON* cjson_trigger_music = cJSON_GetObjectItem(item, "trigger_music");
		cJSON* cjson_repeat_days = cJSON_GetObjectItem(item, "repeat_days");
		cJSON* cjson_enable_snooze = cJSON_GetObjectItem(item, "enable_snooze");

		// Check that the required fields are present
		if (!cJSON_IsNumber(cjson_trigger_time) || !cJSON_IsNumber(cjson_pre_trigger_time)) {
			OLOG_ERROR("Missing required fields in alarm item %d\n", i);
			continue;
		}

		// Read the values and apply defaults to optional fields
		int trigger_time = cjson_trigger_time->valueint;
		int pre_trigger_time = cjson_pre_trigger_time->valueint;
		int volume = cJSON_IsNumber(cjson_volume) ? cjson_volume->valueint : 15;
		int repeat_days = cJSON_IsNumber(cjson_repeat_days) ? cjson_repeat_days->valueint : 0xFF;
		bool enable_snooze = cJSON_IsNumber(cjson_enable_snooze)&&cjson_enable_snooze->valueint==1 ?  true: false;
		
		// Handle string values safely
		char* music_path = NULL;
		if (cJSON_IsString(cjson_trigger_music)) {
			music_path = cjson_trigger_music->valuestring;
		} else {
			music_path = (char*)"/sdcard/music/clock/Energetic Buzz.mp3";  // Default value
		}

		// Create an AlarmItem and add it to the list
		alarm_list.push_back(std::make_shared<AlarmItem>(pre_trigger_time, trigger_time, volume, repeat_days, music_path,enable_snooze));
	}

	// Release the JSON object
	cJSON_Delete(root);
}

void app_alarm::read_json(void) {
	FILE *fp = fopen(ALARM_CONFIG_FILE_PATH, "rb");
	if (fp == NULL) {
		return;
	}

	long length = 0;
	fseek(fp, 0, SEEK_END);
	length = ftell(fp);
	fseek(fp, 0, SEEK_SET);

	if (length <= 0) {
		OLOG_ERROR("%s length error %d\n", ALARM_CONFIG_FILE_PATH, length);
		return;
	}
	char *json_buff = (char *)heap_caps_malloc(length + 1, MALLOC_CAP_SPIRAM);
	if (json_buff == NULL) {
		OLOG_ERROR("heap_caps_malloc error");
		return;
	}
	fread(json_buff, 1, length, fp);
	fclose(fp);
	parse_json(json_buff);
	free(json_buff);
}

void app_alarm::write_json() {
	FILE *file_fd = fopen(ALARM_CONFIG_FILE_PATH, "wb");
	if (file_fd != NULL)
	{
		char *json_data = build_json();
		OLOG_INFO("%s\n", json_data);

		fwrite(json_data, 1, strlen(json_data), file_fd);
		fclose(file_fd);

		free(json_data);
	}else {
		OLOG_ERROR("open file faild\n");
	}
}