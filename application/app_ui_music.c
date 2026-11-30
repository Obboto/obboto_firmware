/*
 * @Date: 2025-02-13 17:01:26
 * @LastEditTime: 2025-05-12 20:29:23
 * @Description: Music-reactive animation
 */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "app_ui_music.h"
#include "app_ui.h"
#include "app_music.h"
#include "es8388.h"
#include "obboto_bsp_config.h"
#include "olog.h"
#include <string.h>
#include "logo_led.h"

#define SAMPLE_BUFFER_SIZE 1024
#define SAMPLE_INTERVAL_MS 100  // Sampling interval of 100 ms
#define MIN_VALID_VOLUME 200    // Minimum valid volume
#define MAX_VOLUME 3000         // Maximum volume
#define TOTAL_FRAMES 29         // The animation contains 30 frames
#define FRAMES_PATH "/sdcard/cartoon/sound"  // Image path

// Volume change thresholds
#define VOLUME_CHANGE_SMALL  200   // Threshold for a small change
#define VOLUME_CHANGE_MEDIUM 500   // Threshold for a medium change
// A large change exceeds VOLUME_CHANGE_MEDIUM

static int16_t sample_buffer[SAMPLE_BUFFER_SIZE];
static int16_t prev_volume = 0;  // Track the previous volume
static int last_frame_index = 0; // Index of the last frame shown

// Audio sampling structure
typedef struct {
    int16_t samples[20];        // Store the sample
    int current_index;          // Current sample index
    bool is_sampling;           // Sampling state
    bool is_complete;           // Sampling complete flag
    TickType_t last_sample_time;// Time of the last sample
} audio_sampling_t;

static audio_sampling_t audio_sampling = {
    .current_index = 0,
    .is_sampling = false,
    .is_complete = false,
    .last_sample_time = 0
};

// Calculate the frame index from the volume
static int volume_to_frame_index(int16_t volume) {
    // Clamp the volume to the valid range
    if (volume < MIN_VALID_VOLUME) {
        volume = MIN_VALID_VOLUME;
    }
    if (volume > MAX_VOLUME) {
        volume = MAX_VOLUME;
    }
    
    // Frame index = (volume - minimum valid volume) / (maximum volume - minimum valid volume) * (total frames - 1)
    return (int)((float)(volume - MIN_VALID_VOLUME) / (MAX_VOLUME - MIN_VALID_VOLUME) * (TOTAL_FRAMES - 1));
}

// Choose the number of frames to play based on the change in volume
static int get_frames_to_play(int16_t volume_change) {
    if (volume_change < VOLUME_CHANGE_SMALL) {
        return 1; // Play one frame for a small volume change
    } else if (volume_change < VOLUME_CHANGE_MEDIUM) {
        return 2; // Play two frames for a medium volume change
    } else {
        return 3; // Play three frames for a large volume change
    }
}

// Start or stop sampling
bool start_audio_sampling(bool start) {
    if (start) {
        if (audio_sampling.is_sampling) {
            return false;
        }
        memset(&audio_sampling, 0, sizeof(audio_sampling));
        audio_sampling.is_sampling = true;
        audio_sampling.last_sample_time = xTaskGetTickCount();
        return true;
    } else {
        if (!audio_sampling.is_sampling) {
            return false;
        }
        audio_sampling.is_sampling = false;
        audio_sampling.is_complete = true;
        return true;
    }
}

// Get the sampling result (only the valid difference)
int16_t get_audio_sample_diff(void) {
    if (!audio_sampling.is_complete || audio_sampling.current_index < 3) {
        OLOG_INFO("采样未完成或样本数不足，当前样本数：%d", audio_sampling.current_index);
        return 0;
    }

    int max_idx = 0, min_idx = 0;
    int16_t max_val = audio_sampling.samples[0];
    int16_t min_val = audio_sampling.samples[0];
    
    for (int i = 1; i < audio_sampling.current_index; i++) {
        if (audio_sampling.samples[i] > max_val) {
            max_val = audio_sampling.samples[i];
            max_idx = i;
        }
        if (audio_sampling.samples[i] < min_val) {
            min_val = audio_sampling.samples[i];
            min_idx = i;
        }
    }

    int16_t valid_max = INT16_MIN;
    int16_t valid_min = INT16_MAX;
    
    for (int i = 0; i < audio_sampling.current_index; i++) {
        if (i == max_idx || i == min_idx) continue;
        
        int16_t val = audio_sampling.samples[i];
        if (val > valid_max) valid_max = val;
        if (val < valid_min) valid_min = val;
    }

    return valid_max - valid_min;
}

// Show a music-reactive animation frame
static void show_music_animation_frames(int16_t volume, int16_t volume_change) {
    // Skip the animation if the volume is below the minimum valid volume
    if (volume < MIN_VALID_VOLUME) {
        OLOG_INFO("音量太小 (%d < %d)，不显示动画", volume, MIN_VALID_VOLUME);
        return;
    }
    
    // Calculate the current frame index
    int frame_index = volume_to_frame_index(volume);
    
    // Choose the number of frames to play based on the volume change
    int frames_to_play = get_frames_to_play(volume_change);
    
    // Keep the frame index in bounds
    if (frame_index >= TOTAL_FRAMES - frames_to_play + 1) {
        frame_index = TOTAL_FRAMES - frames_to_play;
    }
    
    // OLOG_INFO("Volume: %d, change: %d, frame count: %d, first frame: %d",
    //          volume, volume_change, frames_to_play, frame_index);
    
    // Play the requested number of frames
    for (int i = 0; i < frames_to_play; i++) {
        char buff[64];
        sprintf(buff, "%s/%d.png", FRAMES_PATH, frame_index + i);
        // OLOG_INFO("Displaying frame: %s", buff);
        ui_show_png(buff);
        
        // Insert a delay between frames
        vTaskDelay(pdMS_TO_TICKS(40));
    }
    
    // Update the index of the last frame shown
    last_frame_index = frame_index + frames_to_play - 1;
}

static uint8_t music_task_running = 0;

static void _ui_music_task_function(void *pvParameters) {
    i2s_trx_start();
    TickType_t last_sample_time = xTaskGetTickCount();
    
    while (1) {
        if(music_task_running == 0) {
            vTaskDelete(NULL);
        }

        size_t bytes_read = i2s_rx_read((uint8_t *)sample_buffer, sizeof(sample_buffer));
        if (bytes_read == 0) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }

        int16_t max_volume = 0;
        for (int i = 0; i < bytes_read / sizeof(int16_t); i++) {
            int16_t volume = abs(sample_buffer[i]);
            if (volume > max_volume) {
                max_volume = volume;
            }
        }
        
        // Process audio samples first
        if (audio_sampling.is_sampling) {
            if (audio_sampling.current_index < 20) {
                audio_sampling.samples[audio_sampling.current_index] = max_volume;
                audio_sampling.current_index++;
            } else {
                audio_sampling.is_sampling = false;
                audio_sampling.is_complete = true;
            }
        }
        
        // Sample every 100 ms and display the music-reactive animation
        if ((xTaskGetTickCount() - last_sample_time) >= pdMS_TO_TICKS(SAMPLE_INTERVAL_MS)) {
            last_sample_time = xTaskGetTickCount();
            
            // Display the music-reactive animation
            if (!is_showing_gif() && max_volume > MIN_VALID_VOLUME) {
                // Calculate the rate of change in volume
                int16_t volume_change = abs(max_volume - prev_volume);
                if (volume_change > 100) { // Set a minimum change threshold
                    show_music_animation_frames(max_volume, volume_change);
                    prev_volume = max_volume;
                }
            }
        }
                
        vTaskDelay(pdMS_TO_TICKS(20)); // Lower the task frequency to reduce system load
    }
}


void app_ui_music_start(void) {
    if (music_task_running == 1) {
        OLOG_WARN("音乐随动任务已经在运行");
        return;
    }
    music_task_running = 1;
    // Reset audio sampling variables
    reset_audio_sampling();
    logo_led_flow_rainbow(3, 0);
    // Create the music-reactive animation task
    if (xTaskCreatePinnedToCore(_ui_music_task_function, 
                               "ui_music", 
                               1024 * 4, 
                               NULL, 
                               7, 
                               NULL, 
                               0) != pdPASS) {
        OLOG_ERROR("创建音乐随动任务失败");
        return;
    }
    
    OLOG_INFO("音乐随动模块已启动");
}

// Stop audio sampling
static bool stop_audio_sampling(void) {
    return start_audio_sampling(false);
}

//interface for alarm
bool app_ui_music_pause(void){
    static bool been_pause = false;
    if (music_task_running)
    {
        been_pause = true;
        app_ui_music_deinit();
        

        return true;
    }

    if (been_pause && music_task_running == 0)
    {
        been_pause = false;
        app_ui_music_start();

        return true;
    }
    
    return false;
}

void app_ui_music_stop(void) {
    stop_audio_sampling();
}

void app_ui_music_deinit(void) {
    // Set the stop flag so the task can exit on its own
    if (music_task_running ==  1) {
        music_task_running = 0;
        OLOG_INFO("开始清理音乐随动模块...");
    }else{
        OLOG_INFO("音乐随动模块未开启");
        return;
    }
    
    // Stop sampling first so no more data arrives
    if (audio_sampling.is_sampling) {
        OLOG_INFO("停止音频采样...");
        start_audio_sampling(false);
        // Allow time for sampling to stop
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    
    // Clear the UI display
    OLOG_INFO("清除UI显示...");
    ui_clear();
    vTaskDelay(pdMS_TO_TICKS(50));
    logo_led_flow_stop();
    
    // Wait for the UI to finish clearing
    vTaskDelay(pdMS_TO_TICKS(50));
    
    // Reset the related variables
    reset_audio_sampling();
    prev_volume = 0;
    last_frame_index = 0;
    logo_led_on(COLOR_WHITE);
    vTaskDelay(pdMS_TO_TICKS(50));
    OLOG_INFO("音乐随动模块已完全清理");
}

void reset_audio_sampling(void) {
    memset(&audio_sampling, 0, sizeof(audio_sampling));
    prev_volume = 0;
    last_frame_index = 0;
}

