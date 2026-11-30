#include "obbo_mqtt_manager.h"

#include "olog.h"
#include "system_manage.h"
#include "update_token.h"

#include "app_blufi.h"

/*
ToDo:
Update topic subscriptions through events. Verify the clean_session setting.
Test the merge

Doing:

Done:
Build and deploy successfully
Connect and reconnect
Retry topic subscriptions
Publish MQTT messages
Reconfigure and reconnect when the token changes
Review and port external callbacks
Remove app_mqtt
Review MQTT client security and robustness
Review the architecture and implementation
Verify normal operation
*/

//
void obbo_mqtt_manager::mqtt_resubscribe_timer_cb(TimerHandle_t xTimer){
    // retry faild topic
    bool topics_resubscribe_done = true;
    obbo_mqtt_manager& instance = obbo_mqtt_manager::get_instance();
	for (auto it : instance.list) {
		if(it.second->topic_id < 0) {
			if((it.second->topic_id = esp_mqtt_client_subscribe_single(instance.mqtt_client, it.first.c_str(), 0)) < 0) {
				topics_resubscribe_done = false;
			}
		}
	}

    if (topics_resubscribe_done == true) {
        xTimerStop(instance._mqtt_resubscribe_timer,pdMS_TO_TICKS(50));
        xTimerDelete(instance._mqtt_resubscribe_timer,pdMS_TO_TICKS(50));
        instance._mqtt_resubscribe_timer = NULL;
        OLOG_WARN("mqtt_resubscribe_timer resubscribe done delete done");
    }
}

void obbo_mqtt_manager::reset_mqtt_subscribe_topic_status(void) {
	for (auto it : list) {
		it.second->topic_id = -1;
	}
}
//

void obbo_mqtt_manager::mqtt_connected_callback(void) {
    bool need_resubscribe = false;

    // try to subscribe all topics
	for (auto it : list) {
		it.second->topic_id = esp_mqtt_client_subscribe_single(mqtt_client, it.first.c_str(), 0);
		if(it.second->topic_id < 0)
			need_resubscribe = true;
	}

    if (need_resubscribe){
        if (_mqtt_resubscribe_timer != NULL){
            xTimerStop(_mqtt_resubscribe_timer,pdMS_TO_TICKS(50));
            xTimerDelete(_mqtt_resubscribe_timer,pdMS_TO_TICKS(50));
            _mqtt_resubscribe_timer = NULL;
            OLOG_WARN("mqtt_resubscribe_timer was not free correctly recreate now");
        }
        _mqtt_resubscribe_timer = xTimerCreate("mqtt_resubscribe", pdMS_TO_TICKS(5 * 1000), pdTRUE, NULL, mqtt_resubscribe_timer_cb);
        xTimerStart(_mqtt_resubscribe_timer, 0);
    }
}

void obbo_mqtt_manager::mqtt_before_connect_callback(void) {
    // Get the current token
    const char *current_token = get_token();
    
    // Check whether the token has changed
    if (strcmp(mqtt_cfg.credentials.authentication.password, current_token) != 0) {
        OLOG_INFO("检测到token已更新，更新MQTT配置");
        
        mqtt_cfg.credentials.authentication.password = current_token;
        
        // Update the configuration with esp_mqtt_set_config
        esp_err_t ret = esp_mqtt_set_config(mqtt_client, &mqtt_cfg);
        if (ret == ESP_OK) {
            OLOG_INFO("MQTT配置更新成功，使用新token连接");
        } else {
            OLOG_ERROR("MQTT配置更新失败: %s", esp_err_to_name(ret));
        }
    } else {
        OLOG_DEBUG("Token未更新，使用现有配置连接");
    }
}

void obbo_mqtt_manager::mqtt_disconnect_callback(void) {
    reset_mqtt_subscribe_topic_status();
    if (_mqtt_resubscribe_timer != NULL) {
        xTimerStop(_mqtt_resubscribe_timer,pdMS_TO_TICKS(50));
        xTimerDelete(_mqtt_resubscribe_timer,pdMS_TO_TICKS(50));
        _mqtt_resubscribe_timer = NULL;
        OLOG_WARN("mqtt_resubscribe_timer delete now");
    }
}

static void log_error_if_nonzero(const char *message, int error_code)
{
    if (error_code != 0) {
        OLOG_ERROR("Last error %s: 0x%x", message, error_code);
    }
}

void obbo_mqtt_manager::onEvent(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data) {
    OLOG_DEBUG("Event dispatched from event loop base=%s, event_id=%" PRIi32 "", base, event_id);
    esp_mqtt_event_handle_t event = (esp_mqtt_event_handle_t)event_data;
    // esp_mqtt_client_handle_t client = event->client;
    int msg_id;
    switch ((esp_mqtt_event_id_t)event_id) {
    case MQTT_EVENT_CONNECTED:
        OLOG_INFO("MQTT_EVENT_CONNECTED");
        mqtt_connected_callback();
        app_net_connected();
        break;
    case MQTT_EVENT_DISCONNECTED:
        OLOG_INFO("MQTT_EVENT_DISCONNECTED");
        mqtt_disconnect_callback();
        break;

    case MQTT_EVENT_SUBSCRIBED:
        break;

    case MQTT_EVENT_UNSUBSCRIBED:
        OLOG_INFO("MQTT_EVENT_UNSUBSCRIBED, msg_id=%d", event->msg_id);
        break;

    case MQTT_EVENT_PUBLISHED:
        OLOG_INFO("MQTT_EVENT_PUBLISHED, msg_id=%d", event->msg_id);
        break;
    case MQTT_EVENT_ERROR:
        OLOG_INFO("MQTT_EVENT_ERROR");
        if (event->error_handle->error_type == MQTT_ERROR_TYPE_TCP_TRANSPORT) {
            log_error_if_nonzero("reported from esp-tls", event->error_handle->esp_tls_last_esp_err);
            log_error_if_nonzero("reported from tls stack", event->error_handle->esp_tls_stack_err);
            log_error_if_nonzero("captured as transport's socket errno",  event->error_handle->esp_transport_sock_errno);
            OLOG_INFO("Last errno string (%s)", strerror(event->error_handle->esp_transport_sock_errno));
        }
        app_net_disconnected();
        break;

    case MQTT_EVENT_BEFORE_CONNECT:
        OLOG_INFO("MQTT_EVENT_BEFORE_CONNECT");
        mqtt_before_connect_callback();
        break;

    default:
        OLOG_INFO("Other event id:%d", event->event_id);
        break;
    }
}

int obbo_mqtt_manager::publish(const char *topic, const char*data) {
    char buffer[256] = {0};
    const device_info_t *device_info = get_device_info();
    if (device_info != NULL) {
        snprintf(buffer, sizeof(buffer), "/%s/%s/%s", device_info->product_id, device_info->device_id, topic);
        topic = buffer;
    }
    return mqtt_manager::publish(topic , data);
}