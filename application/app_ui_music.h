/*
 * @Date: 2025-02-13 17:01:26
 * @LastEditTime: 2025-02-17 17:03:11
 * @Description: Default file header. Set customMade in koroFileHeader (configuration at https://github.com/OBKoro1/koro1FileHeader/wiki/%E9%85%8D%E7%BD%AE)
 */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

void app_ui_music_start(void);
bool start_audio_sampling(bool start);
int16_t get_audio_sample_diff(void);  // Return only the difference between the valid maximum and minimum

bool app_ui_music_pause(void);
void app_ui_music_deinit(void);

#ifdef __cplusplus
}
#endif
