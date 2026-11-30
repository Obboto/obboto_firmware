#pragma once

#include "mqtt_manager.h"

class obbo_mqtt_manager : public mqtt_manager<obbo_mqtt_manager>
{
private:
	TimerHandle_t _mqtt_resubscribe_timer = NULL;

	friend class mqtt_manager<obbo_mqtt_manager>; // Allow the base class to access the constructor

    obbo_mqtt_manager() = default; // Use a private constructor to enforce the singleton

	void onEvent(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data) override;
public:
	~obbo_mqtt_manager() = default;

	static void mqtt_resubscribe_timer_cb(TimerHandle_t xTimer);
	void reset_mqtt_subscribe_topic_status(void);

	void mqtt_connected_callback(void);
	void mqtt_before_connect_callback(void);
	void mqtt_disconnect_callback(void);

	int publish(const char *topic, const char*data) override;
};
