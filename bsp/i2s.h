
#ifndef _I2S_H
#define _I2S_H

#include <stdio.h>
#include <string.h>
#include "sdkconfig.h"
#include "driver/gpio.h"
#include "driver/i2s.h"
#include "esp_err.h"
#include "esp_log.h"
#include "es8388.h"
#include "driver/i2s_std.h"
#include "driver/i2s_pdm.h"
#include "obboto_bsp_config.h"

//Hold speaker_en high. No additional pin configuration is required.
/* Function declarations */
esp_err_t i2s_init(void);                                           /* Initialize I2S */
void i2s_trx_start(void);                                           /* Start I2S */
void i2s_trx_stop(void);                                            /* Stop I2S */
void i2s_deinit(void);                                              /* Uninstall the I2S driver */
void i2s_set_samplerate_bits_sample(int samplerate,int bits_sample);/* Set the sample rate and bit width */
size_t i2s_tx_write(uint8_t *buffer, uint32_t frame_size);          /* Write data */
size_t i2s_rx_read(uint8_t *buffer, uint32_t frame_size);           /* Read data */

#endif
