#include "ws2812.h"
#include "gifdec.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "app_ui.h"
#include "asc2_1206.h"
#include "asc2_1106.h"
#include "asc2_1109.h"
#include "asc2_0505.h"
#include "asc2_0503.h"
#include "olog.h"
#include "esp_log.h"
#include "lodepng.h"
#include <sys/time.h>
#include <time.h>
#include <string.h>
#include "esp_timer.h"
#include "update_weather.h"
#include "app_scene.h"


#ifndef MAX
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#endif

/* A page is one LED board. Each of the four groups has three pages driven by one pin. */
/* The display uses an 11 by 120 rectangular region on the lower part of the sphere */
#define SHOW_ZONE_WIDTH     120
#define SHOW_ZONE_HEIGHT    11

// External function declarations
extern bool is_in_scene(void);
extern esp_err_t get_user_data_by_key(const char *key, uint8_t *value, int *len);

// Static variable declarations
static uint8_t _screen_buffer[SCREEN_WIDTH * SCREEN_HRIGHT * 3];
//Text layer refresh flag
static uint8_t _str_buffer_flag = 0;
//Text layer
static uint8_t _str_buffer[SCREEN_WIDTH * SCREEN_HRIGHT * 3] = {0};
static TaskHandle_t _ui_handle = NULL;
static QueueHandle_t _gif_queue = NULL;
static SemaphoreHandle_t _screen_sem = NULL;

static bool _is_showing_gif = false;
static bool _gif_allow_time = false;
static bool _disable_gif = false;
static bool _init_flag = false;

// Information about the animation currently playing
static ui_info_t _current_playing_gif = {
    .gif_path = {0},
    .gif_path2 = {0},
    .gif_path3 = {0},
    .gif_path4 = {0},
    .repeat = false,
    .allow_time = false,
    .flag = UI_CLEAR,
    .cb = NULL
};

// Saved animation state
static ui_info_t _saved_gif_state = {
    .gif_path = {0},
    .gif_path2 = {0},
    .gif_path3 = {0},
    .gif_path4 = {0},
    .repeat = false,
    .allow_time = false,
    .flag = UI_INVALID,
};

// Time display flag and data
static portMUX_TYPE _time_switch_mux = portMUX_INITIALIZER_UNLOCKED;
static bool _time_display_enabled = false;
static portMUX_TYPE _time_buffer_mux = portMUX_INITIALIZER_UNLOCKED;
static char _time_display_buffer[6]; // "HH:MM\0"
static int _time_display_x = 0;
static int _time_display_y = 0;
static color_t _time_display_color = COLOR_WHITE;
static ui_time_style_t _time_style = NORMAL_TIME;
static esp_timer_handle_t ui_time_timer;

static portMUX_TYPE _weather_switch_mux = portMUX_INITIALIZER_UNLOCKED;
static bool _weather_display_enabled = false;
static const char *_weather_resource_folder_path = "/sdcard/cartoon/weather/";
static char _weather_name[32] = {0};
static TaskHandle_t _weather_task_handle = NULL;


void translate_color(color_t color, uint8_t *color_rgb) {
    switch(color) {
        case COLOR_WHITE:
            color_rgb[0] = 0xff;
            color_rgb[1] = 0xff;
            color_rgb[2] = 0xff;
            break;
        case COLOR_RED:
            color_rgb[0] = 0xff;
            color_rgb[1] = 0;
            color_rgb[2] = 0;
            break;
        case COLOR_GREEN:
            color_rgb[0] = 0;
            color_rgb[1] = 0xff;
            color_rgb[2] = 0;
            break;
        case COLOR_BLUE:
            color_rgb[0] = 0;
            color_rgb[1] = 0;
            color_rgb[2] = 0xff;
            break;
        case COLOR_YELLOW:
            color_rgb[0] = 0xff;
            color_rgb[1] = 0xff;
            color_rgb[2] = 0;
            break;
    }
}

static int group_offset(int idx) {
    switch (idx) {
        case 0: return 0;
        case 1: return (SCREEN_GROUP_1_LED_NUM);
        case 2: return (SCREEN_GROUP_1_LED_NUM + SCREEN_GROUP_2_LED_NUM);
        case 3: return (SCREEN_GROUP_1_LED_NUM + SCREEN_GROUP_2_LED_NUM + SCREEN_GROUP_3_LED_NUM);
    }
    return 0;
}

static int point2index(int x, int y) {
    if (x >= SHOW_ZONE_WIDTH || y >= SHOW_ZONE_HEIGHT) {
        // printf("err: %d, %d\n", x, y);
        /* The 11-pixel canvas clips the last row of the 12-pixel font. This is acceptable for now. */
        return -1;
    }
    const int page_widght = 10; /* Each page is 10 LEDs wide */
    const int page_height = SHOW_ZONE_HEIGHT;
    const int page_amount = 225; /* Each page contains 225 LEDs */
    const int page_size_per_gounp = 3; /* Each group contains three pages */

    int group_idx = x / (page_widght * page_size_per_gounp);
    x = x % (page_widght * page_size_per_gounp);
    int page_idx = x / page_widght;
    x = x % page_widght;

    int idx = 0;

    if(y<0 && y>-6){
        if (x==5)//Remove the center dot
        {
            return -1;
        }
        x = x>5?x-1:x;
        
        idx =  9*(-y-1);
        if (y % 2 == -1) {
            idx = idx + (9 - x - 1);
        } else {
            idx = idx + x;
        }
        idx += 11*10;//Group offset + offset within the group + 11 * 10 + top offset
    }
    else{
        idx = page_widght * (page_height - y - 1);
        if (y % 2 == 1) {
            idx = idx + (page_widght - x - 1);
        } else {
            idx = idx + x;
        }
    }
    return idx + (page_idx * page_amount) + group_offset(group_idx);
}

static void fill_point(int x, int y, int mode, const uint8_t color[3], uint8_t *buffer) {
    int pos = point2index(x, y) * 3;
    if (mode) {
        buffer[pos] = color[0];
        buffer[pos + 1] = color[1];
        buffer[pos + 2] = color[2];
        // printf("(%d,%d)\n", x, y);
    } else {
        buffer[pos] = 0;
        buffer[pos + 1] = 0;
        buffer[pos + 2] = 0;
    }
}

static void fill_char(int x, int y, const uint8_t chr, const uint8_t color[3], uint8_t *buffer) {
    int tmp_x = x, tmp_y = y;
    int csize = (FONT_1206_HEIGHT / 8 + ((FONT_1206_HEIGHT % 8) ? 1 : 0)) * (FONT_1206_HEIGHT / 2);
    uint8_t tmp_chr = chr - ' ';
    
    uint8_t temp = 0;
    for (int i = 0; i < csize; i++)
    {
        temp = asc2_1206[tmp_chr][i];
        // printf("temp: 0x%x\n", temp);
        for (int j = 0; j < 8; j++) {
            if (temp & 0x80) {
                fill_point(tmp_x, tmp_y, 1, color,buffer);
            } else {
                fill_point(tmp_x, tmp_y, 0, color,buffer);
            }
            temp <<= 1;
            tmp_x++;
            if((tmp_x - x) >= FONT_1206_WIDTH) {
                tmp_x = x;
                tmp_y++;
                break;
            }
        }
    }
}

static void fill_char_0505(int x, int y, const uint8_t chr, const uint8_t color[3], uint8_t *buffer) {
    // Check that the character is in ASCII range 32-126
    if (chr < 32 || chr > 126) {
        return;
    }
    
    // Calculate the glyph index in the font table
    uint8_t char_index = chr - 32;
    
    // Render a 5x5 character
    for (int row = 0; row < FONT_0505_HEIGHT; row++) {
        uint8_t row_data = asc2_0505[char_index][row];
        
        for (int col = 0; col < FONT_0505_WIDTH; col++) {
            // Check whether this pixel should be lit, starting at the most significant bit
            if (row_data & (0x80 >> col)) {
                fill_point(x + col, y + row, 1, color, buffer);
            }
            // Leave the background untouched when the pixel should be off
        }
    }
}

static void fill_char_0503(int x, int y, const uint8_t chr, const uint8_t color[3], uint8_t *buffer) {
    // Check that the character is an ASCII digit from '0' to '9'
    if (chr < '0' || chr > '9') {
        return;
    }
    
    // Calculate the glyph index in the font table
    uint8_t char_index = chr - '0';
    
    // Render a 5x3 character
    for (int row = 0; row < FONT_0503_HEIGHT; row++) {
        uint8_t row_data = asc2_0503[char_index][row];
        
        for (int col = 0; col < FONT_0503_WIDTH; col++) {
            // Check whether this pixel should be lit, starting at the most significant bit
            if (row_data & (0x80 >> col)) {
                fill_point(x+ col, y + row, 1, color, buffer);
            }
            // Leave the background untouched when the pixel should be off
        }
    }
}

static void _normal_time_show(const char *time_str_p , int x , int y){
    const int font_gap = 1; // Character spacing
    const char *time_char_p = time_str_p;
    uint8_t color_rgb[3];
    translate_color(_time_display_color, color_rgb);
    
    // Render characters directly here without calling fill_num
    while ((*time_char_p <= ':') && (*time_char_p >= '0')) {
        uint8_t tmp_chr = *time_char_p - '0'; // Get the numeric value of the current character
        int cur_x = x, cur_y = y;
        
        // Render one character
        for (int i = 0; i < FONT_1106_HEIGHT; i++) {
            uint8_t temp = asc2_1106[tmp_chr][i];
            for (int j = 0; j < 8; j++) {
                // Set the pixel only if temp & 0x80 is nonzero
                if (temp & 0x80) {
                    fill_point(cur_x, cur_y, 1, color_rgb,_screen_buffer);
                }
                // Otherwise leave the background untouched
                
                temp <<= 1;
                cur_x++;
                if ((cur_x - x) >= FONT_1106_WEIGHT) {
                    cur_x = x;
                    cur_y++;
                    break;
                }
            }
        }
        
        // Advance to the next character position
        x += FONT_1106_WEIGHT + font_gap;
        time_char_p++;
    }
}

static void _colorful_time_show(const char *time_str_p , int x , int y){
    int temp_num = 0;

    const char *time_char_p = time_str_p;

    x = x-sfpr_1109_weight[*time_char_p - '0']-sfpr_1109_weight[*(time_char_p+1) - '0'];//42+6+1+6+1+3=59
    // OLOG_INFO("pos:%d",x);
    
    while ((*time_char_p <= ':') && (*time_char_p >= '0')) {
        uint8_t tmp_chr = *time_char_p - '0'; // Convert the character to an array index (0-10)
        int cur_x = x, cur_y = y;
        
        // Render one character
        for (int i = 0; i < 22; i++) {
            uint8_t temp = sfpr_1109[tmp_chr][i];
            for (int j = 0; j < 8; j++) {
                // Check whether the current bit should light the pixel
                if (temp & 0x80) {
                    int temp_pos = point2index(cur_x,cur_y)*3;
                    fill_point(cur_x, cur_y, 1, sfpr_1109_color[temp_num],_screen_buffer);
                }
                
                temp <<= 1;
                cur_x++;
                if ((cur_x - x) >= FONT_1109_WEIGHT) {
                    cur_x = x;
                    cur_y++;
                    break;
                }
            }
        }
        temp_num++;
        // Advance to the next character position
        x += sfpr_1109_weight[tmp_chr];
        time_char_p++;
    }
}

static void _render_time_to_buffer(void) {
    if (!_time_display_enabled) {
        return;
    }
    
    switch (_time_style)
    {
    case NORMAL_TIME:
        _normal_time_show(_time_display_buffer,_time_display_x,_time_display_y);
        break;
    case COLOR_TIME:
        _colorful_time_show(_time_display_buffer,_time_display_x+6+1+6+1+3,0);//Use a vertical offset of -3
        break;
    default:
        break;
    }
}

static void draw_flush() {
    bool show_time = ui_show_time_status();
    bool show_weather = ui_show_weather_status();
    bool showing_gif = _is_showing_gif;
    bool gif_allows_time = _current_playing_gif.allow_time;
    bool in_scene = is_in_scene();

    if (show_time) {
        bool should_draw_time = false;

        // Case 1. A GIF is playing, the time display is enabled, and no scene is active.
        if (showing_gif && gif_allows_time && !in_scene) {
            should_draw_time = true;
        }
        // Case 2. No GIF is playing, the weather page is open, and no scene is active.
        else if (!showing_gif && show_weather && !in_scene) {
            should_draw_time = true;
        }

        if (should_draw_time) {
            xSemaphoreTake(_screen_sem, pdMS_TO_TICKS(1000));
            _render_time_to_buffer();
            xSemaphoreGive(_screen_sem);
        }
        // Case 3. No GIF, weather page, or mode is active. Clear the display and render the time.
        else if (!showing_gif && !show_weather && !in_scene) {
            xSemaphoreTake(_screen_sem, pdMS_TO_TICKS(1000));
            memset(_screen_buffer, 0, sizeof(_screen_buffer));
            _render_time_to_buffer();
            xSemaphoreGive(_screen_sem);
        }
    }

    //Text layer
    xSemaphoreTake(_screen_sem, pdMS_TO_TICKS(1000));
    if (_str_buffer_flag){
        for (int i = 0; i < SCREEN_WIDTH * SCREEN_HRIGHT * 3; i++)
        {
            _screen_buffer[i] |= _str_buffer[i];
        }
        
    }
    xSemaphoreGive(_screen_sem);
    

    ws2812_screen_paint(_screen_buffer);
}

typedef enum {
    ICON_DATE = 0,
} icon_type_t;

static void draw_icon(icon_type_t type) {
    switch (type)
    {
        case ICON_DATE:
            // Read the time
            struct timeval tv;
            if (gettimeofday(&tv, NULL) != 0) {
                ESP_LOGE("app_show_time", "无法获取时间");
                return;
            }
            // Convert the time
            struct tm *tm_info = localtime(&tv.tv_sec);
            uint8_t tens_num = tm_info->tm_mday / 10;
            uint8_t units_num = tm_info->tm_mday % 10;

            const uint8_t icon_x = 42;  // Icon starting X coordinate
            const uint8_t icon_y = 1;   // Icon starting Y coordinate
            uint8_t color_rgb[3];
            
            // 1. Draw the two red rows at the top (9x2).
            translate_color(COLOR_RED, color_rgb);
            for (int row = 0; row < 2; row++) {
                for (int col = 0; col < 9; col++) {
                    fill_point(icon_x + col, icon_y + row, 1, color_rgb, _screen_buffer);
                }
            }
            
            // 2. Draw the white left, right, and bottom borders.
            translate_color(COLOR_WHITE, color_rgb);
            // Left border (x=0, y=2-7)
            for (int row = 2; row < 8; row++) {
                fill_point(icon_x, icon_y + row, 1, color_rgb, _screen_buffer);
            }
            // Right border (x=8, y=2-7)
            for (int row = 2; row < 8; row++) {
                fill_point(icon_x + 8, icon_y + row, 1, color_rgb, _screen_buffer);
            }
            // Bottom border (x=0-8, y=7)
            for (int col = 0; col < 9; col++) {
                fill_point(icon_x + col, icon_y + 7, 1, color_rgb, _screen_buffer);
            }
            
            // 3. Clear the digit area to black (pixels off).
            // uint8_t black_color[3] = {0, 0, 0};
            // // Left digit area (x=1-3, y=2-6)
            // for (int row = 2; row < 7; row++) {
            //     for (int col = 1; col < 4; col++) {
            //         fill_point(icon_x + col, icon_y + row, 1, black_color, _screen_buffer);
            //     }
            // }
            // // Right digit area (x=5-7, y=2-6)
            // for (int row = 2; row < 7; row++) {
            //     for (int col = 5; col < 8; col++) {
            //         fill_point(icon_x + col, icon_y + row, 1, black_color, _screen_buffer);
            //     }
            // }
            
            // 4. Draw inverted digits. Glyph bits of 1 are off and bits of 0 light up white.
            translate_color(COLOR_WHITE, color_rgb);
            
            // Draw the tens digit in the left area
            if (tens_num < 10) {  // Check that the digit is valid
                for (int row = 0; row < FONT_0503_HEIGHT; row++) {
                    uint8_t font_data = asc2_0503[tens_num][row];
                    for (int bit = 0; bit < FONT_0503_WIDTH; bit++) {
                        // Invert the glyph so the 0 bits light up
                        if ((font_data & (0x80 >> bit)) == 0) {
                            fill_point(icon_x + 1 + bit, icon_y + 2 + row, 1, color_rgb, _screen_buffer);
                        }
                    }
                }
            }

            //Draw the divider
            for(int i = 0; i < 5; i++){
                fill_point(icon_x + 4, icon_y+2 + i, 1, color_rgb, _screen_buffer);
            }
            
            // Draw the ones digit in the right area
            if (units_num < 10) {  // Check that the digit is valid
                for (int row = 0; row < FONT_0503_HEIGHT; row++) {
                    uint8_t font_data = asc2_0503[units_num][row];
                    for (int bit = 0; bit < FONT_0503_WIDTH; bit++) {
                        // Invert the glyph so the 0 bits light up
                        if ((font_data & (0x80 >> bit)) == 0) {
                            fill_point(icon_x + 5 + bit, icon_y + 2 + row, 1, color_rgb, _screen_buffer);
                        }
                    }
                }
            }
            
            break;
        default:
            break;
    }
}

static void _ui_process(void *args) {
    ui_info_t ui_info;
    ui_info_t ui_info_backup;
    bool has_interrupt = false;

    while(1) {
        if (has_interrupt || xQueueReceive(_gif_queue, &ui_info, portMAX_DELAY) == pdTRUE) {
            gd_GIF *gif = NULL;
            ui_info_t *ui_info_p = &ui_info;
            bool repeat = false;

            if (has_interrupt) {
                has_interrupt = false;
                ui_info_p = &ui_info_backup;
            }

            if (ui_info_p->flag == UI_CLEAR) {
                OLOG_INFO("screen_clear");
                _is_showing_gif = false;
                memset(_screen_buffer, 0, SCREEN_WIDTH * SCREEN_HRIGHT * 3);

                //Disable text layer rendering
                _str_buffer_flag = 0;
                
                // Show on the display
                draw_flush();
                
                memset(&_current_playing_gif, 0, sizeof(_current_playing_gif));
                continue;
            } else if (ui_info_p->flag == UI_DELETE) {
                vTaskDelete(NULL);
                _ui_handle = NULL;
                return;
            } else if (ui_info_p->flag == UI_GIF) {
                _is_showing_gif = true;
                // Save the current animation details in _current_playing_gif
                memcpy(&_current_playing_gif, ui_info_p, sizeof(ui_info_t));

                gif = gd_open_gif(ui_info_p->gif_path);
                OLOG_INFO("start gif %s", ui_info_p->gif_path);
                repeat = ui_info_p->repeat;

                while (gif != NULL) {
                    // mark timestamp
                    TickType_t t0 = xTaskGetTickCount();

                    // get frame from gif
                    int ret = gd_get_frame(gif);
                    if (ret == -1) {
                        OLOG_ERROR("gd_get_frame -1");
                        break;
                    }
                    
                    // Render the GIF frame into the buffer
                    gd_render_frame(gif, _screen_buffer);
                    
                    draw_flush();

                    // Check for new requests that interrupt the current animation
                    if (xQueueReceive(_gif_queue, &ui_info_backup, 0) == pdTRUE) {
                        has_interrupt = true;
                        break;  // Exit the current animation loop immediately
                    }
                    
                    // calculate delay time
                    int delta_ms = (xTaskGetTickCount() - t0) / portTICK_PERIOD_MS;
                    int tar_delay_ms = gif->gce.delay * 10;
                    int delay_ms = (tar_delay_ms > delta_ms) ? (tar_delay_ms - delta_ms) : 1;
                    vTaskDelay(pdMS_TO_TICKS(delay_ms));
                    
                    if (ret == 0) {
                        if (repeat) {
                            gd_rewind(gif);
                            // OLOG_INFO("repeat gif %s", ui_info_p->gif_path);
                        } else {
                            break;
                        }
                    }
                }

                if (gif != NULL) {
                    gd_close_gif(gif);
                    gif = NULL;
                }

                _is_showing_gif = false;
                OLOG_INFO("end gif %s", ui_info_p->gif_path);
                
                // Clear the buffer
                memset(_screen_buffer, 0, SCREEN_WIDTH * SCREEN_HRIGHT * 3);
                
                // Call the callback if it exists and playback was not interrupted
                if (ui_info_p->cb != NULL && !has_interrupt) {
                    ui_info_p->cb();
                }

                // Wait briefly for the callback to finish
                vTaskDelay(pdMS_TO_TICKS(50));

                draw_flush();

            } else if (ui_info_p->flag == UI_GIF_COMPOSITE) {
                _is_showing_gif = true;
                memcpy(&_current_playing_gif, ui_info_p, sizeof(ui_info_t));
                
                // Open all GIF files with non-null paths
                gd_GIF *gif1 = ui_info_p->gif_path[0] ? gd_open_gif(ui_info_p->gif_path) : NULL;
                gd_GIF *gif2 = ui_info_p->gif_path2[0] ? gd_open_gif(ui_info_p->gif_path2) : NULL;
                gd_GIF *gif3 = ui_info_p->gif_path3[0] ? gd_open_gif(ui_info_p->gif_path3) : NULL;
                gd_GIF *gif4 = ui_info_p->gif_path4[0] ? gd_open_gif(ui_info_p->gif_path4) : NULL;
                
                OLOG_INFO("开始合成GIF播放: %s, %s, %s, %s", 
                          ui_info_p->gif_path, 
                          ui_info_p->gif_path2, 
                          ui_info_p->gif_path3,
                          ui_info_p->gif_path4);
                
                bool repeat = ui_info_p->repeat;
                uint8_t *temp_buf = NULL;
                
                // Check that at least one GIF is valid
                if (gif1 || gif2 || gif3 || gif4) {
                    temp_buf = heap_caps_malloc(SCREEN_WIDTH * SCREEN_HRIGHT * 3, 
                                              MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                }
                
                if (temp_buf) {
                    // Fetch the first frame in advance
                    if (gif1) {
                        gd_get_frame(gif1);
                    }
                    if (gif2) {
                        gd_get_frame(gif2);
                    }
                    if (gif3) {
                        gd_get_frame(gif3);
                    }
                    if (gif4) {
                        gd_get_frame(gif4);
                    }
                    
                    // Reset the frame counter at the start of composite GIF playback
                    static int debug_frame_count = 0;
                    debug_frame_count = 0;  // Reset at the start of each new composite animation

                    bool animation_complete = false;
                    TickType_t last_frame_time = xTaskGetTickCount();
                    TickType_t animation_start_time = xTaskGetTickCount();  // Record the animation start time

                    while (!animation_complete) {
                        xSemaphoreTake(_screen_sem, pdMS_TO_TICKS(1000));
                        memset(_screen_buffer, 0, sizeof(_screen_buffer));
                        memset(temp_buf, 0, SCREEN_WIDTH * SCREEN_HRIGHT * 3);
                        
                        // Render all valid GIFs
                        if (gif1) {
                            gd_render_frame(gif1, temp_buf);
                        }
                        
                        // Overlay the other GIFs
                        if (gif2) {
                            uint8_t *frame2 = heap_caps_calloc(1, SCREEN_WIDTH * SCREEN_HRIGHT * 3, 
                                                             MALLOC_CAP_SPIRAM);
                            if (frame2) {
                                gd_render_frame(gif2, frame2);
                                for (int i = 0; i < SCREEN_WIDTH * SCREEN_HRIGHT * 3; i++) {
                                    if (frame2[i] > temp_buf[i]) temp_buf[i] = frame2[i];
                                }
                                heap_caps_free(frame2);
                            }
                        }
                        
                        if (gif3) {
                            uint8_t *frame3 = heap_caps_calloc(1, SCREEN_WIDTH * SCREEN_HRIGHT * 3, 
                                                             MALLOC_CAP_SPIRAM);
                            if (frame3) {
                                gd_render_frame(gif3, frame3);
                                for (int i = 0; i < SCREEN_WIDTH * SCREEN_HRIGHT * 3; i++) {
                                    if (frame3[i] > temp_buf[i]) temp_buf[i] = frame3[i];
                                }
                                heap_caps_free(frame3);
                            }
                        }
                        
                        if (gif4) {
                            uint8_t *frame4 = heap_caps_calloc(1, SCREEN_WIDTH * SCREEN_HRIGHT * 3, 
                                                             MALLOC_CAP_SPIRAM);
                            if (frame4) {
                                gd_render_frame(gif4, frame4);
                                for (int i = 0; i < SCREEN_WIDTH * SCREEN_HRIGHT * 3; i++) {
                                    if (frame4[i] > temp_buf[i]) temp_buf[i] = frame4[i];
                                }
                                heap_caps_free(frame4);
                            }
                        }
                        
                        // Copy the composite frame to the display buffer
                        memcpy(_screen_buffer, temp_buf, SCREEN_WIDTH * SCREEN_HRIGHT * 3);

                        xSemaphoreGive(_screen_sem);

                        draw_flush();
                        
                        // Use the longest frame delay
                        int target_delay_ms = 20; // Minimum delay
                        if (gif1) target_delay_ms = MAX(target_delay_ms, gif1->gce.delay * 10);
                        if (gif2) target_delay_ms = MAX(target_delay_ms, gif2->gce.delay * 10);
                        if (gif3) target_delay_ms = MAX(target_delay_ms, gif3->gce.delay * 10);
                        if (gif4) target_delay_ms = MAX(target_delay_ms, gif4->gce.delay * 10);
                        
                        // Measure the actual rendering time
                        int render_time_ms = (xTaskGetTickCount() - last_frame_time) * portTICK_PERIOD_MS;
                        int wait_time = target_delay_ms - render_time_ms;
                        if (wait_time < 5) wait_time = 5;
                        
                        // Check for interruption
                        if (xQueueReceive(_gif_queue, &ui_info_backup, pdMS_TO_TICKS(wait_time)) == pdTRUE) {
                            has_interrupt = true;
                            break;
                        }
                        
                        last_frame_time = xTaskGetTickCount();
                        
                        // Fetch the next frame
                        int ret1 = gif1 ? gd_get_frame(gif1) : 0;
                        int ret2 = gif2 ? gd_get_frame(gif2) : 0;
                        int ret3 = gif3 ? gd_get_frame(gif3) : 0;
                        int ret4 = gif4 ? gd_get_frame(gif4) : 0;
                        
                        // Increment the frame count
                        debug_frame_count++;
                        
                        // Log debug information every 10 frames
                        // if (debug_frame_count % 10 == 0) {
                        //     OLOG_INFO("Debug frame %d: gif1=%p(ret=%d), gif2=%p(ret=%d), gif3=%p(ret=%d), gif4=%p(ret=%d)", 
                        //               debug_frame_count, gif1, ret1, gif2, ret2, gif3, ret3, gif4, ret4);
                        // }

                        // Check whether the animation has ended
                        if (!repeat) {
                            //End the whole animation when any valid GIF ends
                            bool any_gif_ended = false;
                            
                            if (gif1 && ret1 == 0) {
                                any_gif_ended = true;
                            }
                            if (gif2 && ret2 == 0) {
                                any_gif_ended = true;
                            }
                            if (gif3 && ret3 == 0) {
                                any_gif_ended = true;
                            }
                            if (gif4 && ret4 == 0) {
                                any_gif_ended = true;
                            }
                            
                            // Check for errors
                            if (gif1 && ret1 == -1) {
                                OLOG_ERROR("GIF1播放出错: ret=%d (帧%d)，结束合成动画", ret1, debug_frame_count);
                                any_gif_ended = true;
                            }
                            if (gif2 && ret2 == -1) {
                                OLOG_ERROR("GIF2播放出错: ret=%d (帧%d)，结束合成动画", ret2, debug_frame_count);
                                any_gif_ended = true;
                            }
                            if (gif3 && ret3 == -1) {
                                OLOG_ERROR("GIF3播放出错: ret=%d (帧%d)，结束合成动画", ret3, debug_frame_count);
                                any_gif_ended = true;
                            }
                            if (gif4 && ret4 == -1) {
                                OLOG_ERROR("GIF4播放出错: ret=%d (帧%d)，结束合成动画", ret4, debug_frame_count);
                                any_gif_ended = true;
                            }
                            
                            // End the whole animation when any GIF ends or fails
                            animation_complete = any_gif_ended;
                            
                            // if (debug_frame_count % 10 == 0) {
                            //     OLOG_INFO("Animation state: any GIF ended=%d, animation complete=%d", any_gif_ended, animation_complete);
                            // }
                            
                            // Keep the timeout as a safeguard
                            TickType_t current_time = xTaskGetTickCount();
                            int elapsed_seconds = (current_time - animation_start_time) * portTICK_PERIOD_MS / 1000;
                            
                            if (elapsed_seconds > 10) {
                                OLOG_ERROR("动画播放超时（%d秒），强制结束", elapsed_seconds);
                                animation_complete = true;
                            }
                            
                            if (debug_frame_count > 100) {
                                OLOG_ERROR("动画播放帧数过多（%d帧），强制结束", debug_frame_count);
                                animation_complete = true;
                            }
                        }

                        // Reset the GIFs when looping
                        if (repeat) {
                            if (gif1 && ret1 == 0) gd_rewind(gif1);
                            if (gif2 && ret2 == 0) gd_rewind(gif2);
                            if (gif3 && ret3 == 0) gd_rewind(gif3);
                            if (gif4 && ret4 == 0) gd_rewind(gif4);
                        }
                    }
                }
                
                // Release resources
                if (temp_buf) heap_caps_free(temp_buf);
                
                if (gif1) gd_close_gif(gif1);
                if (gif2) gd_close_gif(gif2);
                if (gif3) gd_close_gif(gif3);
                if (gif4) gd_close_gif(gif4);
                
                _is_showing_gif = false;
                OLOG_INFO("合成GIF播放结束");
                
                // Invoke the callback
                if (ui_info_p->cb && !has_interrupt) {
                    ui_info_p->cb();
                }
            } else if (ui_info_p->flag == UI_REFRESH) {
                draw_flush();
            } else if (ui_info_p->flag == UI_INFO) {
                xSemaphoreTake(_screen_sem, pdMS_TO_TICKS(1000));
                memset(_screen_buffer, 0, SCREEN_WIDTH * SCREEN_HRIGHT * 3);
                //draw icon
                draw_icon(ICON_DATE);
                //get weather info
                weather_info_t *weather_info = get_weather_info();
                char temp[8] = {0}; char humidity[8] = {0};
                strcpy(temp, weather_info->curr_temp);
                strcpy(humidity, weather_info->humidity);

                uint8_t temp_len = strlen(temp);
                uint8_t humidity_len = strlen(humidity);
                char *dot = strstr(temp,".");
                if(dot){
                    temp_len -= strlen(dot);
                    *dot = '\0';
                }
                char *precent_sign = strstr(temp,"%");
                if(precent_sign){
                    humidity_len -= strlen(precent_sign);
                    *precent_sign = '\0';
                }
                //draw string
                ui_show_string(42+12,0,"H",COLOR_WHITE,FONT_0505);ui_show_string(42+12+4,0,":",COLOR_WHITE,FONT_0505);ui_show_string(42+12+8,0,humidity,COLOR_WHITE,FONT_0503);ui_show_string(42+12+10+8,0,"%",COLOR_WHITE,FONT_0505);
                ui_show_string(42+12,6,"T",COLOR_WHITE,FONT_0505);ui_show_string(42+12+4,6,":",COLOR_WHITE,FONT_0505);ui_show_string(42+12+8,6,temp,COLOR_WHITE,FONT_0503);ui_show_string(42+12+10+8,6,"C",COLOR_WHITE,FONT_0505);
                //Overlay the text layer
                for (int i = 0; i < SCREEN_WIDTH * SCREEN_HRIGHT * 3; i++) {
                    _screen_buffer[i] |= _str_buffer[i];
                }

                xSemaphoreGive(_screen_sem);
                // Refresh the display buffer
                // draw_flush();
                ws2812_screen_paint(_screen_buffer);
            }
        }
        // vTaskDelay(pdMS_TO_TICKS(10)); // Pause briefly to limit the task's CPU usage
    }
}

/****************************************Public UI interface *********************************************/
void ui_disable_gif(void) {
    if (!_init_flag) {
        return;
    }
    _disable_gif = true;
    ui_clear();
}

void ui_enable_gif(void) {
    if (!_init_flag) {
        return;
    }
    _disable_gif = false;
}

bool is_showing_gif(void) {
    return _is_showing_gif;
}

void ui_clear_screen_buffer(void) {
    if (!_init_flag) {
        return;
    }
    xSemaphoreTake(_screen_sem, pdMS_TO_TICKS(1000));
    memset(_screen_buffer, 0, SCREEN_WIDTH * SCREEN_HRIGHT * 3);
    xSemaphoreGive(_screen_sem);
}


void ui_clear_string(void) {
    _str_buffer_flag = 0;
    memset(_str_buffer, 0, sizeof(_str_buffer));
}

//Render text into the text layer
void ui_show_string(int x, int y, const char *str, color_t color , ui_font_size_t font_size) {
    const char *tmp = str;
    int tmp_x = x;
    
    uint8_t color_rgb[3];
    translate_color(color, color_rgb);

    while ((*tmp <= '~') && (*tmp >= ' '))
    {
        switch (font_size) {
            case FONT_0503:
                fill_char_0503(tmp_x, y, *tmp, color_rgb,_str_buffer);
                tmp_x += 4;
                break;
            case FONT_0505:
                fill_char_0505(tmp_x, y, *tmp, color_rgb,_str_buffer);
                tmp_x += FONT_0505_WIDTH;
                break;
            case FONT_1206:
                fill_char(tmp_x, y, *tmp, color_rgb,_str_buffer);
                tmp_x += FONT_1206_WIDTH;
                break;
            default:
                break;
        }
        tmp++;
        // printf("%c\n", *tmp);
    }
}

void ui_enable_string(void){
    _str_buffer_flag = 1;//TODO: Revisit the purpose of this flag
}

void ui_disable_string(void){
    _str_buffer_flag = 0;
}

void ui_show_gif(const char* gif_path, bool repeat, ui_callback cb) {
    if (!_init_flag || _disable_gif) {
        return;
    }
    ui_info_t temp;
    memset(&temp, 0, sizeof(temp));
    strncpy(temp.gif_path, gif_path, sizeof(temp.gif_path) - 1);
    temp.repeat = repeat;
    temp.flag = UI_GIF;
    temp.cb = cb;
    temp.allow_time = false;
    xQueueSend(_gif_queue, &temp, 0);
}

void ui_show_gif_with_time(const char* gif_path, bool repeat, ui_callback cb) {
    if (!_init_flag || _disable_gif) {
        return;
    }
    ui_info_t temp;
    memset(&temp, 0, sizeof(temp));
    strncpy(temp.gif_path, gif_path, sizeof(temp.gif_path) - 1);
    temp.repeat = repeat;
    temp.flag = UI_GIF;
    temp.cb = cb;
    temp.allow_time = true;
    xQueueSend(_gif_queue, &temp, 0);
}

void ui_clear(void) {
    if (!_init_flag) {
        return;
    }
    
    ui_info_t temp;
    temp.flag = UI_CLEAR;
    temp.cb = NULL;
    xQueueSend(_gif_queue, &temp, pdMS_TO_TICKS(50));
    
    // vTaskDelay(pdMS_TO_TICKS(50));
}

void ui_flush(void){
    if (!_init_flag) {
        return;
    }
    
    ui_info_t temp;
    temp.flag = UI_REFRESH;
    temp.cb = NULL;
    xQueueSend(_gif_queue, &temp, pdMS_TO_TICKS(50));
}

void ui_show_rgb(uint8_t start_color[3], uint8_t end_color[3]) {
    xSemaphoreTake(_screen_sem, pdMS_TO_TICKS(1000));
    /* A smaller factor yields a brighter display */
    // float factor = 1.5;
    for (int i = 0; i < SCREEN_LED_AMOUNT; i++) {
        float factor = (float)i / (SCREEN_LED_AMOUNT - 1);
        _screen_buffer[i * 3] = (uint8_t)(start_color[0] + (end_color[0] - start_color[0]) * factor);
        _screen_buffer[i * 3 + 1] = (uint8_t)(start_color[1] + (end_color[1] - start_color[1]) * factor);
        _screen_buffer[i * 3 + 2] = (uint8_t)(start_color[2] + (end_color[2] - start_color[2]) * factor);
    }

    // uint8_t temp[3];
    // for (int y = 0; y < SHOW_ZONE_HEIGHT; y++) {
    //     factor = (SHOW_ZONE_HEIGHT - y) * 1.0 / SHOW_ZONE_HEIGHT;
    //     for (int x = 0; x < SHOW_ZONE_WIDTH; x++) {
    //         temp[0] = (uint8_t)(start_color[0] + (end_color[0] - start_color[0]) * factor);
    //         temp[1] = (uint8_t)(start_color[1] + (end_color[1] - start_color[1]) * factor);
    //         temp[2] = (uint8_t)(start_color[2] + (end_color[2] - start_color[2]) * factor);
    //         fill_point(x, y, 1, temp);
    //     }
    //     printf("%f, %d %d %d\n", factor, temp[0], temp[1], temp[2]);
    // }
    xSemaphoreGive(_screen_sem);
    draw_flush();
}

void ui_show_png(const char* png_path) {
    unsigned char* image;
    unsigned width, height;
    unsigned error = lodepng_decode24_file(&image, &width, &height, png_path);
    if (error) {
        OLOG_ERROR("ui_show_png %s fail: %s\n", png_path, lodepng_error_text(error));
    } else {
        // OLOG_INFO("ui_show_png %s: %d %d\n", png_path, width, height);
        xSemaphoreTake(_screen_sem, pdMS_TO_TICKS(1000));
        memcpy(_screen_buffer, image, sizeof(_screen_buffer));
        xSemaphoreGive(_screen_sem);
        free(image);
        draw_flush();
    }
}

void app_ui_deinit(void) {
    if (!_init_flag) {
        return;
    }
    ui_info_t temp;
    temp.flag = 0xff;
    temp.cb = NULL;
    xQueueSend(_gif_queue, &temp, 0);
    _init_flag = false;
}

void app_ui_init(void) {
    if (_init_flag == false)
    {
        uint8_t color[3] = {0, 0, 0};
        ws2812_screen_clear(color);
        vTaskDelay(pdMS_TO_TICKS(100));

        uint8_t value = 0;
        int len = 0;
        if (get_user_data_by_key("brightness", &value, &len) == ESP_OK) {
            OLOG_INFO("brightness %d", value);
            ws2812_screen_set_brightness(value);
            ws2812_logo_set_brightness(value);
        }
        
        if (_screen_sem == NULL)
        {
            _screen_sem = xSemaphoreCreateBinary();
        }
        if (_gif_queue == NULL) {
            _gif_queue = xQueueCreate(10, sizeof(ui_info_t));
        }
        if (_ui_handle == NULL) {
            xTaskCreatePinnedToCore(_ui_process, "ui", 1024 * 8, NULL, configMAX_PRIORITIES - 1, &_ui_handle, 1);
        }
        if(_screen_sem != NULL && _gif_queue != NULL && _ui_handle != NULL){
            _init_flag = true;
            OLOG_ERROR("app_ui_init scuess");
        }else{
            OLOG_ERROR("app_ui_init fail");
        }
    }
}

/**
 * @brief Save the state of the animation currently playing
 * @return true if saved, false if no animation is playing
 */
bool ui_save_current_gif(void) {
    if (!_is_showing_gif) {
        printf("没有动画正在播放\n");
        _saved_gif_state.flag = UI_INVALID;
        return false;
    }

    if (strcmp(_current_playing_gif.gif_path,"/sdcard/cartoon/states/wififail.gif") == 0)
    {
       printf("不保存断网动画\n");
    }else {
        // Read the current animation details from _current_playing_gif
        memcpy(&_saved_gif_state, &_current_playing_gif, sizeof(ui_info_t));
        printf("保存动画状态: %s, repeat: %d\n", _saved_gif_state.gif_path, _saved_gif_state.repeat);
    }
    
    return true;
}

/**
 * @brief Restore the previously saved animation state
 * @return true if restored, false if no animation state was saved
 */
bool ui_restore_saved_gif(void) {
    if (_saved_gif_state.flag == UI_INVALID) {
        OLOG_INFO("没有已保存的动画状态");
        ui_clear();
        return false;
    }

    if (_disable_gif) {
        OLOG_INFO("动画功能已禁用");
        return false;
    }

    OLOG_INFO("恢复动画状态: %s, flag: %d", _saved_gif_state.gif_path, _saved_gif_state.flag);
    
    // Choose how to resume playback based on the saved animation type
    if (_saved_gif_state.flag == UI_GIF_COMPOSITE) {
        ui_show_composite_gifs(_saved_gif_state.gif_path, 
                              _saved_gif_state.gif_path2, 
                              _saved_gif_state.gif_path3, 
                              _saved_gif_state.gif_path4, 
                              _saved_gif_state.repeat, 
                              CLEAR_AFTER_SHOW);
    } else {
        ui_show_gif(_saved_gif_state.gif_path, _saved_gif_state.repeat, CLEAR_AFTER_SHOW);
    }
    
    return true;
}

/**
 * @brief Play a composite animation of up to four GIFs
 * 
 * @param gif_path1 Path to the first GIF, or NULL to omit it
 * @param gif_path2 Path to the second GIF, or NULL to omit it
 * @param gif_path3 Path to the third GIF, or NULL to omit it
 * @param gif_path4 Path to the fourth GIF, or NULL to omit it
 * @param repeat Whether to loop playback
 * @param cb Playback completion callback
 */
void ui_show_composite_gifs(const char* gif_path1, const char* gif_path2, 
                           const char* gif_path3, const char* gif_path4,
                           bool repeat, ui_callback cb) {
    if (!_init_flag || _disable_gif) {
        return;
    }
    
    ui_info_t temp;
    memset(&temp, 0, sizeof(temp));
    
    // Copy the GIF path safely and leave it empty if the input is NULL
    if (gif_path1) strncpy(temp.gif_path, gif_path1, sizeof(temp.gif_path) - 1);
    if (gif_path2) strncpy(temp.gif_path2, gif_path2, sizeof(temp.gif_path2) - 1);
    if (gif_path3) strncpy(temp.gif_path3, gif_path3, sizeof(temp.gif_path3) - 1);
    if (gif_path4) strncpy(temp.gif_path4, gif_path4, sizeof(temp.gif_path4) - 1);
    
    temp.repeat = repeat;
    temp.flag = UI_GIF_COMPOSITE;
    temp.allow_time = false;
    temp.cb = cb;
    
    xQueueSend(_gif_queue, &temp, 0);
}

//refactor time and weather

static void ui_time_timer_cb(void){
    // OLOG_INFO("update time cb");
    char time_str[6];  // "HH:MM\0"
    // Read the time
    struct timeval tv;
    if (gettimeofday(&tv, NULL) != 0) {
        ESP_LOGE("app_show_time", "无法获取时间");
        return;
    }
    
    // Convert the time
    struct tm *tm_info = localtime(&tv.tv_sec);
    if (tm_info == NULL) {
        ESP_LOGE("app_show_time", "无法转换时间");
        return;
    }
    
    // Format the time string
    snprintf(time_str, sizeof(time_str), "%02d:%02d", tm_info->tm_hour, tm_info->tm_min);

    // taskENTER_CRITICAL(&_time_buffer_mux);// Use an event group to address the thread-safety issue
    strncpy(_time_display_buffer, time_str, sizeof(_time_display_buffer));
    _time_display_buffer[sizeof(_time_display_buffer) - 1] = '\0';
    if (is_in_scene() == false && is_showing_gif() == false) {//Prevent this call from interrupting the looping animation during meditation
        // Call the UI display function
        ui_info_t temp;
        temp.flag = UI_REFRESH;
        temp.cb = NULL;
        xQueueSend(_gif_queue, &temp, 0);
    }
}

void ui_show_time_open(void){
    _time_display_x = 42;
    _time_display_y = 0;

    taskENTER_CRITICAL(&_time_switch_mux);
    _time_display_enabled = true;
    taskEXIT_CRITICAL(&_time_switch_mux);

    set_in_scene(scene_info);

    ui_time_timer_cb();

    if (ui_time_timer == NULL)
    {
        esp_timer_create_args_t timer_config = {
            .arg = NULL,
            .name = "ui_time_timer",
            .dispatch_method = ESP_TIMER_TASK,
            .callback = ui_time_timer_cb
        };

        if(esp_timer_create(&timer_config, &ui_time_timer) == ESP_OK && 
            esp_timer_start_periodic(ui_time_timer, 60 * 1000 * 1000) == ESP_OK){
            OLOG_INFO("ui_time_timer start");
        }else{
            OLOG_ERROR("ui_time_timer error");
        }
    }
}

void ui_show_time_close(void){
    taskENTER_CRITICAL(&_time_switch_mux);
    _time_display_enabled = false;
    taskEXIT_CRITICAL(&_time_switch_mux);

    if (ui_time_timer != NULL){
        esp_timer_stop(ui_time_timer);
        esp_timer_delete(ui_time_timer);
        ui_time_timer = NULL;
    }

    ui_info_t temp;
    temp.flag = UI_CLEAR;
    temp.cb = NULL;
    xQueueSend(_gif_queue, &temp, 0);

    OLOG_INFO("close time show");

    exit_resident_scene(scene_info);
}

bool ui_show_time_status(void){
    taskENTER_CRITICAL(&_time_switch_mux);
    bool statue = _time_display_enabled;
    taskEXIT_CRITICAL(&_time_switch_mux);
    return statue;
}

void ui_set_time_style(ui_time_style_t style){
    _time_style = style;
}

static void ui_weather_timer_cb(void){
    esp_err_t ret = update_weather();
    if (ret == ESP_OK) {
        const weather_info_t *weather = get_weather_info();
        if (weather == NULL) return;
        memset(_weather_name, '\0', sizeof(_weather_name));
        strcpy(_weather_name,weather->weather);
        OLOG_INFO("天气更新成功: %s, %s°C", weather->weather, weather->curr_temp);
    } else {
        OLOG_ERROR("天气更新失败: %s", esp_err_to_name(ret));
    }
}

static void ui_weather_readering_task(void *param){
    //Update the weather
    ui_weather_timer_cb();
    //Start the timer
    esp_timer_handle_t weather_timer;
    esp_timer_create_args_t timer_config = {
        .arg = NULL,
        .name = "ui_weather_timer",
        .dispatch_method = ESP_TIMER_TASK,
        .callback = ui_weather_timer_cb
    };

    if(esp_timer_create(&timer_config, &weather_timer) == ESP_OK && 
        esp_timer_start_periodic(weather_timer, 60 * 60 * 1000 * 1000) == ESP_OK){
        OLOG_INFO("ui_weather_timer start");
    }else{
        OLOG_ERROR("weather_timer error");
        vTaskDelete(NULL);
    }

    //Splicing weather resource file
    while (1){
        if (_weather_name[0] != 0){
            char weather_type[20] = {0};
            strcpy(weather_type,_weather_name);
            char weather_resource_file_path[60] = {0};
            sniprintf(weather_resource_file_path,sizeof(weather_resource_file_path),
                    "%s%c%s.gif",_weather_resource_folder_path,weather_type[0]+32,weather_type+1);
            OLOG_INFO("weather_resource_file_path %s",weather_resource_file_path);
            if (sd_file_exists(weather_resource_file_path)){
                gd_GIF *gif = gd_open_gif(weather_resource_file_path);
                while (gif != NULL) {//Start decoding and check whether the weather needs updating
                    // mark timestamp
                    TickType_t t0 = xTaskGetTickCount();
                    // get frame from gif
                    int ret = gd_get_frame(gif);
                    if (ret == -1) {
                        OLOG_ERROR("gd_get_frame -1");
                        break;
                    }
                    
                    if(_is_showing_gif != true && is_in_scene() == false){
                        // Render the GIF frame into the buffer
                        gd_render_frame(gif, _screen_buffer);
                        draw_flush();
                    }
                    // calculate delay time
                    int delta_ms = (xTaskGetTickCount() - t0) / portTICK_PERIOD_MS;
                    int tar_delay_ms = gif->gce.delay * 10;
                    int delay_ms = (tar_delay_ms > delta_ms) ? (tar_delay_ms - delta_ms) : 1;
                    vTaskDelay(pdMS_TO_TICKS(delay_ms));

                    if (strcmp(weather_type,_weather_name) != 0 || ui_show_weather_status() != true){
                        break;
                    }            
                    if (ret == 0){
                        gd_rewind(gif);
                    }
                }
                if (gif != NULL) {
                    gd_close_gif(gif);
                }
                if (ui_show_weather_status() != true){
                    goto CLEAN;
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }

CLEAN:
    //Stop the timer
    esp_timer_stop(weather_timer);
    esp_timer_delete(weather_timer);
    weather_timer = NULL;
    ui_info_t temp;
    temp.flag = UI_CLEAR;
    temp.cb = NULL;
    xQueueSend(_gif_queue, &temp, 0);
    _weather_task_handle = NULL;
    vTaskDelete(NULL);
}

void ui_show_weather_open(void){
    taskENTER_CRITICAL(&_weather_switch_mux);
    _weather_display_enabled = true;
    taskEXIT_CRITICAL(&_weather_switch_mux);
    set_in_scene(scene_info);
    if (_weather_task_handle == NULL)
    {
        xTaskCreatePinnedToCore(ui_weather_readering_task, "weather_task", 1024 * 8, NULL, configMAX_PRIORITIES - 1, &_weather_task_handle, 1);
    }
}

void ui_show_weather_close(void){
    taskENTER_CRITICAL(&_weather_switch_mux);
    _weather_display_enabled = false;
    taskEXIT_CRITICAL(&_weather_switch_mux);
    exit_resident_scene(scene_info);
}

bool ui_show_weather_status(void){
    taskENTER_CRITICAL(&_weather_switch_mux);
    bool statue = _weather_display_enabled;
    taskEXIT_CRITICAL(&_weather_switch_mux);
    return statue;
}

void ui_show_date_icon(void) {
    if (!_init_flag) {
        return;
    }
    
    ui_info_t temp;
    temp.flag = UI_INFO;
    temp.cb = NULL;
    xQueueSend(_gif_queue, &temp, pdMS_TO_TICKS(50));
}

static esp_timer_handle_t ui_info_date_timer = NULL;

static void ui_info_date_timer_cb(void *resume_weather) {
    if (ui_time_timer != NULL) {
        ui_time_timer_cb();
        esp_timer_start_periodic(ui_time_timer, 60 * 1000 * 1000);
    }
    if (((bool)resume_weather) == true) {
        ui_show_weather_open();
    }
    
    esp_err_t err = esp_timer_delete(ui_info_date_timer);
    if (err == ESP_OK) {
        ui_info_date_timer = NULL;
        OLOG_INFO("ui_info_date_timer delete success");
    }
    
}

void ui_show_info_date(void) {
    if (ui_show_time_status() != true || is_in_scene() == true || is_showing_gif() == true) {
        return;
    }

    if (ui_info_date_timer != NULL) {
        return;
    }

    if (ui_time_timer != NULL && esp_timer_is_active(ui_time_timer)) {
        esp_timer_stop(ui_time_timer);
    }
    bool resume_weather = false;
    if (ui_show_weather_status() == true) {
        ui_show_weather_close();
        vTaskDelay(pdMS_TO_TICKS(100));
        resume_weather = true;
    }
    
    //Start the timer
    esp_timer_create_args_t timer_config = {
        .arg = (void *)resume_weather,
        .name = "ui_info_date_timer",
        .dispatch_method = ESP_TIMER_TASK,
        .callback = ui_info_date_timer_cb
    };

    if(esp_timer_create(&timer_config, &ui_info_date_timer) == ESP_OK && 
       esp_timer_start_once(ui_info_date_timer, 5 * 1000 * 1000) == ESP_OK) {
        OLOG_INFO("ui_info_date_timer start");
    }

    ui_info_t temp;
    temp.flag = UI_INFO;
    temp.cb = NULL;
    xQueueSend(_gif_queue, &temp, pdMS_TO_TICKS(50));
}
