#include "app_scene.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/timers.h"
#include "app_ui.h"
#include "app_music.h"
#include "ws2812.h"
#include "es8388.h"
#include "olog.h"

static scene_mode_t _is_in_scene = {0}; 

/// gif
static ui_list_t _gif_config;
static int _gif_idx = -1;
static TimerHandle_t _gif_timer;
static bool _in_gif_scene = false;
static void _next_gif(void);

/// music
static music_list_t _music_config;
static TimerHandle_t _music_timer;
static int _music_idx = -1;
static bool _music_finish = false;
static bool _in_music_scene = false;
static void _next_music(void);


static void _gif_norepeat_callback(void) {
    OLOG_INFO("_gif_norepeat_callback");
    _next_gif();
}

static void _gif_repeat_timer_cb(TimerHandle_t xTimer) {
    OLOG_INFO("_gif_repeat_timer_cb");
    xTimerDelete(_gif_timer, 0);
    _gif_timer = NULL;
    // ui_clear();
    _next_gif();
}

static void _next_gif(void) {
    OLOG_INFO("_next_gif %d", _gif_idx);
    if (_gif_idx + 1 >= _gif_config.gifs_num) {
        OLOG_WARN("gif finish");
        if (_gif_config.repeat) {
            _gif_idx = -1;
        } else {
            ui_show_list_stop();
            return;
        }
    }
    _gif_idx++;

    ws2812_screen_set_brightness(_gif_config.gifs[_gif_idx].brightness);

    if (_gif_config.gifs[_gif_idx].interval_s == 0) {
        ui_show_gif(_gif_config.gifs[_gif_idx].path, false, _gif_norepeat_callback);
    } else if (_gif_config.gifs[_gif_idx].interval_s < 0) {
        ui_show_gif(_gif_config.gifs[_gif_idx].path, true, NULL);
    } else {
        // repeat
        ui_show_gif(_gif_config.gifs[_gif_idx].path, true, NULL);
        if (_gif_timer == NULL) {
            _gif_timer = xTimerCreate("scene_gif",
                            pdMS_TO_TICKS(_gif_config.gifs[_gif_idx].interval_s * 1000),
                            pdFALSE, NULL, _gif_repeat_timer_cb);
            if (_gif_timer != NULL) {
                xTimerStart(_gif_timer, portMAX_DELAY);
            } else {
                OLOG_ERROR("create timer fail");
            }
        } else {
            OLOG_ERROR("something wrong");
        }
    }
}

static void _music_norepeat_callback(void) {
    OLOG_INFO("_music_norepeat_callback");
    _next_music();
}

static void _music_repeat_timer_cb(TimerHandle_t xTimer) {
    OLOG_INFO("_music_repeat_timer_cb");
    xTimerDelete(_music_timer, 0);//Calling xTimerDelete() on the current FreeRTOS timer from its own callback can deadlock or crash
    _music_timer = NULL;
    app_music_stop();
    _next_music();
}

static void _next_music(void) {
    OLOG_INFO("_next_music, %d", _music_idx);
    if (_music_idx + 1 >= _music_config.musics_num) {
        OLOG_WARN("music finish");
        if (_music_config.repeat) {
            _music_idx = -1;
            _music_finish = false;
        } else {
            music_play_list_stop();
            return;
        }
    }
    _music_idx++;

    es8388_spkvol_set(_music_config.musics[_music_idx].volume);

    if (_music_config.musics[_music_idx].interval_s == 0) {
        if (_music_config.musics[_music_idx].path[0] == '/') {
            app_music_play(_music_config.musics[_music_idx].path, false, _music_norepeat_callback);
        } else {
            app_music_play_online(_music_config.musics[_music_idx].path, false, _music_norepeat_callback);
        }
    } else if (_music_config.musics[_music_idx].interval_s < 0) {
        if (_music_config.musics[_music_idx].path[0] == '/') {
            app_music_play(_music_config.musics[_music_idx].path, true, NULL);
        } else {
            app_music_play_online(_music_config.musics[_music_idx].path, true, NULL);
        }
    } else {
        // repeat
        if (_music_config.musics[_music_idx].path[0] == '/') {
            app_music_play(_music_config.musics[_music_idx].path, true, NULL);
        } else {
            app_music_play_online(_music_config.musics[_music_idx].path, true, NULL);
        }
        if (_music_timer == NULL) {
            _music_timer = xTimerCreate("scene_music",
                                        pdMS_TO_TICKS(_music_config.musics[_music_idx].interval_s * 1000),
                                        pdFALSE, NULL, _music_repeat_timer_cb);
            if (_music_timer != NULL) {
                xTimerStart(_music_timer, portMAX_DELAY);
            } else {
                OLOG_ERROR("create timer fail");
            }
        } else {
            OLOG_ERROR("something wrong");
        }
    }
}

//// ui
void ui_show_list(ui_list_t *config) {
    OLOG_INFO("ui_show_list");
    if (_in_gif_scene) {
        ui_show_list_stop();
    }
    _gif_idx = -1;

    memcpy(&_gif_config, config, sizeof(ui_list_t));
    _in_gif_scene = true;
    _next_gif();
}

void ui_show_list_stop(void) {
    OLOG_INFO("ui_show_list_stop");
    if (is_showing_gif()) {
        ui_clear();
    }
    if (_gif_timer != NULL) {
        xTimerDelete(_gif_timer, 0);
        _gif_timer = NULL;
    }
    if (_gif_config.cb != NULL) {
        _gif_config.cb();
    }
    _in_gif_scene = false;
    if (is_in_scene() && !is_playing_music_list()) {
        unset_in_scene();
    }
}

bool is_showing_gif_list(void) {
    return _in_gif_scene;
}

//// music
void music_play_list(music_list_t *config) {
    OLOG_INFO("music_play_list");
    if (_in_music_scene) {
        music_play_list_stop();
        vTaskDelay(pdMS_TO_TICKS(500));
    }
    _music_idx = -1;

    memcpy(&_music_config, config, sizeof(music_list_t));
    _in_music_scene = true;
    _next_music();
}

//interface for alarm
bool music_play_list_pause(void){
    if (_in_music_scene == false) {
        return false;
    }
    OLOG_INFO("music_play_list_pause");
    //TODO: Resume playback from the paused position. The current solution is temporary.
    if (_music_timer != NULL) {
        if (xTimerIsTimerActive(_music_timer) == pdTRUE) {
            xTimerStop(_music_timer, portMAX_DELAY);
        }
        //Release the associated resources
        void *timer_data = pvTimerGetTimerID(_music_timer);
        if (timer_data) {
            free(timer_data);
        }
        // Delete the timer itself
        if (xTimerDelete(_music_timer, portMAX_DELAY) != pdPASS) {
            OLOG_INFO(" music Timer deletion failed\n");
        } else {
            _music_timer = NULL;
        }
    }

    app_music_stop();

    if(--_music_idx < -1)
        _music_idx = -1;
    return true;
}

//interface for alarm
bool music_play_list_resume(void){
    if (_in_music_scene == false) {
        return false;

    }
    OLOG_INFO("music_play_list_resume");
    _next_music();
    return true;
}

//interface for alarm
bool ui_show_list_pause(void){
    if (_in_gif_scene == false) {
        return false;
    }
    OLOG_INFO("ui_show_list_pause");
    //TODO: Resume playback from the paused position. The current solution is temporary.
    if (_gif_timer != NULL) {
        if (xTimerIsTimerActive(_gif_timer) == pdTRUE) {
            xTimerStop(_gif_timer, portMAX_DELAY);
        }
        //Release the associated resources
        void *timer_data = pvTimerGetTimerID(_gif_timer);
        if (timer_data) {
            free(timer_data);
        }
        // Delete the timer itself
        if (xTimerDelete(_gif_timer, portMAX_DELAY) != pdPASS) {
            OLOG_INFO("gif Timer deletion failed\n");
        } else {
            _gif_timer = NULL;
        }
    }

    ui_clear();

    if(--_gif_idx < -1)
        _gif_idx = -1;
    return true;
}

//interface for alarm
bool ui_show_list_resume(void){
    if (_in_gif_scene == false) {
        return false;
    }
    OLOG_INFO("ui_show_list_resume");
    _next_gif();
    return true;
}

void music_play_list_stop(void) {
    OLOG_INFO("music_play_list_stop");
    if (is_playing_music()) {
        app_music_stop();
    }
    if (_music_timer != NULL) {
        xTimerDelete(_music_timer, 0);
        _music_timer = NULL;
    }
    if (_music_config.cb != NULL) {
        _music_config.cb();
    }
    _in_music_scene = false;
    if (is_in_scene() && !is_showing_gif_list()) {
        unset_in_scene();
    }
}

bool is_playing_music_list(void) {
    return _in_music_scene;
}

///////////////////////////////////mode manager////////////////////////////////////////////////

static scene_mode_enum_t last_front_scene = scene_none;

void set_in_scene(scene_mode_enum_t mode) {
    if (mode >= scene_none && mode <= scene_ota) {
        _is_in_scene.sys_mode = mode;
    } else if (mode > scene_ota && mode <= scene_info) {
        _is_in_scene.resident_mode = mode;
    } else if (mode > scene_info && mode <= scene_focus) {
        if (mode == scene_alarm) {
            last_front_scene = _is_in_scene.front_mode; 
            ui_show_list_pause();
            music_play_list_pause();
        }

        _is_in_scene.front_mode = mode;
        logo_led_on(COLOR_WHITE);
    } else if (mode > scene_focus && mode < scene_max) {
        _is_in_scene.background_mode[0] = scene_none;
        _is_in_scene.background_mode[1] = scene_none;
        switch (mode) {
            case scene_drop:
                _is_in_scene.background_mode[0] = mode;
                if(_is_in_scene.front_mode == scene_none) logo_led_blink(COLOR_BLUE,1000,1000,-1,NULL);
                break;
            case scene_schedule:
                _is_in_scene.background_mode[1] = mode;
                break;
            default:
                break;
        }
    }
}

//exit front mode
void unset_in_scene(void) {
    if (_is_in_scene.front_mode == scene_alarm) {
        switch (last_front_scene)
        {
        case scene_sleep:
        case scene_meditation:
        case scene_focus:
            ui_show_list_resume();
            music_play_list_resume();
            break;
        case scene_sync_music:
            app_ui_music_start();
            break;
        default:
            break;
        }

        _is_in_scene.front_mode = last_front_scene;
    }else {
        _is_in_scene.front_mode = scene_none;
    }
    
    if (_is_in_scene.background_mode[0] == scene_drop) {
        logo_led_blink(COLOR_BLUE,1000,1000,-1,NULL);
    }
}

void exit_sys_scene(scene_mode_enum_t mode) {
    switch (mode)
    {
        case scene_overhot:
            _is_in_scene.sys_mode = scene_none;
            break;
        case scene_ota:
            _is_in_scene.sys_mode = scene_none;
            break;
        default:
            break;
    }
}

void exit_bg_scene(scene_mode_enum_t mode) {
    switch (mode)
    {
        case scene_drop:
            logo_led_on(COLOR_WHITE);
            _is_in_scene.background_mode[0] = scene_none;
            break;
        case scene_schedule:
            _is_in_scene.background_mode[1] = scene_none;
            break;
        default:
            break;
    }
}

void exit_resident_scene(scene_mode_enum_t mode) {
    switch (mode)
    {
        case scene_info:
            _is_in_scene.resident_mode = scene_none;
            break;
        default:
            break;
    }
}

//return full device mode
scene_mode_t in_which_scene(void) {
    return _is_in_scene;
}

//is device in any front mode
bool is_in_scene(void) {
    return !(_is_in_scene.front_mode == scene_none);
}
