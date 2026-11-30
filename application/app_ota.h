#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

bool is_has_new_firmware(const char out_fw_url[256]);
bool app_ota_start(const char fw_url[256]);

const char* get_fw_version(void);
bool is_in_ota(void);

void boot_form_factory(void);
void boot_form_ota0(void);


#ifdef __cplusplus
}
#endif