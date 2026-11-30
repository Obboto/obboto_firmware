#pragma once

typedef struct {
    char msg_id[15];
    char gif_path[128];
    char music_path[128];
}drop_msg_t;

void app_drop_msg_init(void);
bool app_add_drop_msg(const char *msg_id , const char *gif_path , const char *music_path);
void app_show_drop_msg(void);