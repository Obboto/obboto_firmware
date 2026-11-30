#include "obboto_bsp_config.h"
#include <string.h>
#include "hammer.h"

int o_mkdir_p(const char *path) {
    char dir[256];
    char tmp[256 + 7];

    char *p = NULL;
    strcpy(dir, path);

    if (dir[0] == '/') {
        p = strchr(dir + 1, '/');
    } else {
        p = strchr(dir, '/');
    }

    while (p) {
        *p = '\0';
        snprintf(tmp, sizeof(tmp), "%s%s", SDCARD_MOUNT_POINT, dir);
        mkdir(tmp, 0777);

        *p = '/';
        p = strchr(p + 1, '/');
    }

    snprintf(tmp, sizeof(tmp), "%s%s", SDCARD_MOUNT_POINT, dir);
    if (mkdir(tmp, 0777) == -1) {
        return -1;
    }

    return 0;
}

const char* o_basename(const char *path) {
    const char *base = strrchr(path, '/');

    if (base == NULL) {
        return path;
    } else {
        return base + 1;
    }
}

uint8_t hex_char_to_int(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    } else if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    } else if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    } else {
        return 0;
    }
}

void hex_string_to_hex_data(const char *hex_string, uint8_t *hex_data) {
    size_t len = strlen(hex_string);
    for (size_t i = 0; i < len / 2; i++) {
        hex_data[i] = (hex_char_to_int(hex_string[2*i]) << 4) + hex_char_to_int(hex_string[2*i + 1]);
    }
}
