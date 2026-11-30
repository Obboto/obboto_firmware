#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "i2s.h"
#include "obboto_bsp_config.h"

/* Function declarations */
uint8_t es8388_init(void);                                    /* Initialize the ES8388 */
esp_err_t es8388_deinit(void);                                          /* Reset or suspend ES8388 initialization */
esp_err_t es8388_write_reg(uint8_t reg, uint8_t val);                   /* Write an ES8388 register */
esp_err_t es8388_read_reg(uint8_t reg_add, uint8_t *p_data);            /* Read an ES8388 register */
void es8388_sai_cfg(uint8_t fmt, uint8_t len);                          /* Set the SAI operating mode */
void es8388_hpvol_set(uint8_t volume);                                  /* Set headphone volume */
void es8388_spkvol_set(uint8_t volume);                                 /* Set speaker volume */
void es8388_3d_set(uint8_t depth);                                      /* Set 3D surround sound */
void es8388_adda_cfg(uint8_t dacen, uint8_t adcen);                     /* Configure the ES8388 DAC and ADC */
void es8388_output_cfg(uint8_t o1en, uint8_t o2en);                     /* Configure ES8388 DAC output channels */
void es8388_mic_gain(uint8_t gain);                                     /* Set ES8388 microphone PGA gain */
void es8388_alc_ctrl(uint8_t sel, uint8_t maxgain, uint8_t mingain);    /* Configure ES8388 automatic level control (ALC) */
void es8388_input_cfg(uint8_t in);                                      /* Configure ES8388 ADC output channels */
void es8388_set_voice_mute(bool enable);
esp_err_t es8388_duplex_mode_init(void);

#ifdef __cplusplus
}
#endif
