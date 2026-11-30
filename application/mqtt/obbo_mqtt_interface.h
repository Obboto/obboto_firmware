#pragma once

#ifdef __cplusplus
extern "C" {
#endif

void obbo_mqtt_start(void);
int obbo_mqtt_publish(const char *topic, const char*data);

#ifdef __cplusplus
}
#endif