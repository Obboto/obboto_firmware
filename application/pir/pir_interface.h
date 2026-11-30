#pragma once

#ifdef __cplusplus
extern "C" {
#endif

void pir_start(int factory_version);
int pir_read_state(int idx);
void pir_sensitive_adjustment(int sensitive_level,int idx);
bool pir_is_trigger(int event);

#ifdef __cplusplus
}
#endif