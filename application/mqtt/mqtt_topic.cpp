#include "mqtt_topic.h"

void mqtt_topic::msg_handle(const char *msg_content , int msg_len) {
	if (msg_handle_func) {
		msg_handle_func(msg_content, msg_len);
	}
}

