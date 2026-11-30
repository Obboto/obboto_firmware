#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int o_mkdir_p(const char *path);
const char* o_basename(const char *path);
uint8_t hex_char_to_int(char c);
void hex_string_to_hex_data(const char *hex_string, uint8_t *hex_data);

#ifdef __cplusplus
}
#endif