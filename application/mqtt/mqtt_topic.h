#pragma once

#include <string>

template <class T> class mqtt_manager;

class mqtt_topic
{
private:

	std::string topic;
	void (*msg_handle_func)(const char *msg_content , int msg_len) = nullptr;
	mqtt_topic() = default;
public:
	int topic_id = -1;
	template<class T>
	explicit mqtt_topic(std::string topic, void (*msg_handle)(const char *msg_content , int msg_len), mqtt_manager<T> &manager) 
		:topic(topic), msg_handle_func(msg_handle) {
		manager.add_topic(this->topic , *this);
	}
	~mqtt_topic() = default;

	void msg_handle(const char *msg_content , int msg_len);
};
