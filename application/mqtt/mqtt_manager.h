#pragma once

#include <map>
#include <string>
#include "mqtt_client.h"

#include "olog.h"

#include "mqtt_topic.h"

// #define SHOW_MQTT_MSG

#ifdef SHOW_MQTT_MSG
#include "esp_log.h"
#define TAG "MQTT"
#endif

template <class T>
class mqtt_manager
{
protected:
	esp_mqtt_client_config_t mqtt_cfg = {};
	esp_mqtt_client_handle_t mqtt_client = nullptr;
	std::map<std::string , mqtt_topic*>list;
	
	mqtt_manager() = default;
	~mqtt_manager() = default;

	static void mqtt_event_handler(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data) {
		OLOG_INFO("Event dispatched from event loop base=%s, event_id=%" PRIi32 "", base, event_id);
		esp_mqtt_event_handle_t event = (esp_mqtt_event_handle_t)event_data;
		switch ((esp_mqtt_event_id_t)event_id) {
			case MQTT_EVENT_DATA:
				std::string topic_name(event->topic, event->topic_len);
				#ifdef SHOW_MQTT_MSG
				ESP_LOGI(TAG,"topic=%s",event->topic);
				ESP_LOGI(TAG,"data=%s",event->data);
				#endif
				for (auto it : T::get_instance().list) {
					if (it.first == topic_name) {
						it.second->msg_handle(event->data, event->data_len);
						break;
					}
				}
				break;
		}
		T::get_instance().onEvent(handler_args, base, event_id, event_data);
	}

	// Implemented by subclasses
	virtual void onEvent(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data) = 0;
public:
	static T& get_instance(void) {
		static T instance;
		return instance;
	}

	void add_topic(std::string &topic_name , mqtt_topic &topic_entity) {
		list[topic_name] = &topic_entity;
	}

	void config(const esp_mqtt_client_config_t& cfg) {
		mqtt_cfg = cfg;
	}
	
	void connect() {
		if (mqtt_cfg.broker.address.hostname == nullptr) {
			OLOG_ERROR("mqtt config is emtpy");
			return;
		}
		
		if (mqtt_client == nullptr) {
			mqtt_client = esp_mqtt_client_init(&mqtt_cfg);
			esp_mqtt_client_register_event(mqtt_client, MQTT_EVENT_ANY, mqtt_event_handler, NULL);
		}
	
		esp_mqtt_client_start(mqtt_client);
	}

	virtual int publish(const char *topic, const char*data) {
		if (mqtt_client == nullptr || data == nullptr) {
			OLOG_ERROR("nullptr");
			return -1;
		}
		
		return esp_mqtt_client_publish(mqtt_client, topic, data, strlen(data), 0, 0);
	}
};

