#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>

#define CLEAR_AFTER_SHOW    ui_clear

// Color type
typedef enum {
    COLOR_WHITE = 0,
    COLOR_RED,
    COLOR_GREEN,
    COLOR_BLUE,
    COLOR_YELLOW,
    
    COLOR_MAX,
} color_t;

// UI information flags
typedef enum {
    UI_CLEAR   = 0x00,
    UI_GIF     = 0x01,
    UI_GIF_COMPOSITE = 0x02,
    UI_REFRESH,
    UI_INFO,

    UI_VALID   = 0xFD,
    UI_INVALID = 0xFE,
    UI_DELETE  = 0xFF,
} ui_info_flag_t;

typedef enum {
    NORMAL_TIME = 0,
    COLOR_TIME    ,

    MAX_TIME_STYLE,
}ui_time_style_t;

typedef enum {
    FONT_0503 = 0,
    FONT_0505,
    FONT_1206,
}ui_font_size_t;

// Callback type
typedef void (*ui_callback)(void);

// UI information structure
typedef struct {
    char gif_path[128];
    char gif_path2[128];  // Second GIF path
    char gif_path3[128];  // Third GIF path
    char gif_path4[128];  // Fourth GIF path
    bool repeat;
    bool allow_time;
    ui_info_flag_t flag;
    ui_callback cb;
} ui_info_t;

// Function declarations
void translate_color(color_t color, uint8_t *color_rgb);

void app_ui_init(void);
void app_ui_deinit(void);

void ui_show_icon(void);

void ui_clear_string(void);
void ui_show_string(int x, int y, const char *str, color_t color, ui_font_size_t font_size);
void ui_enable_string(void);
void ui_disable_string(void);

void ui_show_gif(const char* gif_path, bool repeat, ui_callback cb);
void ui_show_gif_with_time(const char* gif_path, bool repeat, ui_callback cb);
void ui_show_png(const char* png_path);
void ui_clear_screen_buffer(void);
void ui_clear(void);
void ui_flush(void);

bool is_showing_gif(void);
void ui_disable_gif(void);
void ui_enable_gif(void);

void ui_show_rgb(uint8_t start_color[3], uint8_t end_color[3]);
bool ui_restore_saved_gif(void);
bool ui_save_current_gif(void);

void ui_show_composite_gifs(const char* gif_path1, const char* gif_path2, 
                           const char* gif_path3, const char* gif_path4,
                           bool repeat, ui_callback cb);

//refactor time and weather
void ui_set_time_style(ui_time_style_t style);
void ui_show_time_open(void);
void ui_show_time_close(void);
bool ui_show_time_status(void);

void ui_show_weather_open(void);
void ui_show_weather_close(void);
bool ui_show_weather_status(void);

void ui_show_date_icon(void);


void ui_show_info_date(void);

#ifdef __cplusplus
}
#endif
