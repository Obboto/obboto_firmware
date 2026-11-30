#pragma once
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*music_callback)(void);

void app_music_play(const char *path, bool repeat, music_callback cb);
void app_music_play_online(const char *url, bool repeat, music_callback cb);
void app_music_stop(void);
void app_music_init(void);
void app_music_deinit(void);
bool is_playing_music(void);

#ifdef __cplusplus
}
#endif

