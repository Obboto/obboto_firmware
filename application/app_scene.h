#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SCENE_GIF_MAX       10
#define SCENE_MUSIC_MAX     10

typedef void (*list_callback)(void);

typedef struct {
    struct {
        char path[128];
        int32_t interval_s; // 0 = play once, >0 = timed playback, -1 = loop indefinitely
        uint8_t brightness;
    } gifs[SCENE_GIF_MAX];
    uint8_t gifs_num;
    bool repeat;
    list_callback cb;
} ui_list_t;

typedef struct {
    struct {
        char path[128];
        int32_t interval_s; // 0 = play once, >0 = timed playback, -1 = loop indefinitely
        uint8_t volume;
    } musics[SCENE_MUSIC_MAX];
    uint8_t musics_num;
    bool repeat;
    list_callback cb;
} music_list_t;

void ui_show_list(ui_list_t *config);
void ui_show_list_stop(void);

void music_play_list(music_list_t *config);
void music_play_list_stop(void);

bool is_showing_gif_list(void);
bool is_playing_music_list(void);

typedef enum{
    scene_none = 0,
    scene_overhot,
    scene_ota,

    scene_info,
    //front sceen
    scene_sleep,
    scene_alarm,
    scene_meditation,
    scene_sync_music,
    scene_focus,

    scene_drop,
    scene_schedule,

    scene_max,
}scene_mode_enum_t;

typedef struct {
    scene_mode_enum_t sys_mode;
    scene_mode_enum_t front_mode;         //sleep , foucs , medication , sync music
    scene_mode_enum_t background_mode[2]; //[0]->scene_drop [1]->scene_schedule
    scene_mode_enum_t resident_mode;      //time or weather
}scene_mode_t;

void set_in_scene(scene_mode_enum_t mode);
void unset_in_scene(void);
void exit_sys_scene(scene_mode_enum_t mode);
void exit_bg_scene(scene_mode_enum_t mode);
void exit_resident_scene(scene_mode_enum_t mode);
scene_mode_t in_which_scene(void);
bool is_in_scene(void);

//interface for alarm
// bool music_play_list_pause(void);
// bool music_play_list_resume(void);
// bool ui_show_list_pause(void);
// bool ui_show_list_resume(void);

#ifdef __cplusplus
}
#endif
