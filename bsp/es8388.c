
#include "es8388.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_system.h"
#include "driver/i2c.h"
#include "driver/gpio.h"
#include "driver/i2s.h"
#include "iic.h"
#include "i2s.h"

i2c_obj_t es8388_i2c_master;

/**
 * @brief       Write to an I2C register
 * @param       slave_addr ES8388 address
 * @param       reg_add Register address
 * @param       data Data to write
 * @retval      None
 */
esp_err_t es8388_write_reg(uint8_t reg_addr, uint8_t data)
{
    i2c_buf_t buf[2] = {
        {.len = 1, .buf = &reg_addr},
        {.len = 1, .buf = &data},
    };

    esp_err_t ret = i2c_transfer(&es8388_i2c_master, ES8388_I2C_ADDR >> 1, 2, buf, I2C_FLAG_STOP);

    // printf("?>>>> %x\n", ret);

    return ESP_OK;
}

/**
 * @brief       Read data
 * @param       reg_add Register address
 * @param       p_data Destination for the read data
 * @retval      None
 */
esp_err_t es8388_read_reg(uint8_t reg_addr, uint8_t *pdata)
{
    i2c_buf_t buf[2] = {
        {.len = 1, .buf = &reg_addr},
        {.len = 1, .buf = pdata},
    };

    i2c_transfer(&es8388_i2c_master, ES8388_I2C_ADDR >> 1, 2, buf, I2C_FLAG_WRITE | I2C_FLAG_READ | I2C_FLAG_STOP);
    return ESP_OK;
}

/**
 * @brief       Initialize the ES8388
 * @param       None
 * @retval      0 on successful initialization
 *              Other values are error codes
 */
uint8_t es8388_init(void)
{
    esp_err_t ret_val = ESP_OK;

    es8388_i2c_master = iic_init(I2C_NUM_0);

    ret_val |= es8388_write_reg(0, 0x80);       /* Soft-reset the ES8388 */
    ret_val |= es8388_write_reg(0, 0x00);
    vTaskDelay(100);                            /* Wait for reset */

    ret_val |= es8388_write_reg(0x01, 0x58);
    ret_val |= es8388_write_reg(0x01, 0x50);
    ret_val |= es8388_write_reg(0x02, 0xF3);
    ret_val |= es8388_write_reg(0x02, 0xF0);

    ret_val |= es8388_write_reg(0x03, 0x09);    /* Disable microphone bias power */
    ret_val |= es8388_write_reg(0x00, 0x06);    /* Enable the reference and the 500K driver */
    ret_val |= es8388_write_reg(0x04, 0x00);    /* Configure DAC power with all channels off */
    ret_val |= es8388_write_reg(0x08, 0x00);    /* Leave MCLK undivided */
    ret_val |= es8388_write_reg(0x2B, 0x80);    /* Set DACLRC to match ADCLRC */

    ret_val |= es8388_write_reg(0x09, 0x88);    /* Set left and right ADC PGA gain to +24 dB */
    ret_val |= es8388_write_reg(0x0C, 0x4C);    /* Route the left ADC to both channels and use 16-bit audio */
    ret_val |= es8388_write_reg(0x0D, 0x02);    /* Set the ADC MCLK-to-sample-rate ratio to 256 */
    ret_val |= es8388_write_reg(0x10, 0x00);    /* Set left ADC digital volume attenuation to its minimum */
    ret_val |= es8388_write_reg(0x11, 0x00);    /* Set right ADC digital volume attenuation to its minimum */

    ret_val |= es8388_write_reg(0x17, 0x18);    /* Use 16-bit DAC audio */
    ret_val |= es8388_write_reg(0x18, 0x02);    /* Set the DAC MCLK-to-sample-rate ratio to 256 */
    ret_val |= es8388_write_reg(0x1A, 0x00);    /* Set left DAC digital volume attenuation to its minimum */
    ret_val |= es8388_write_reg(0x1B, 0x00);    /* Set right DAC digital volume attenuation to its minimum */
    ret_val |= es8388_write_reg(0x27, 0xB8);    /* Left mixer */
    ret_val |= es8388_write_reg(0x2A, 0xB8);    /* Right mixer */
    vTaskDelay(100);

    // for (int i = 0; i < 9; i++) {
    //     uint8_t data = 0xFF;
    //     es8388_read_reg(i, &data);
    //     printf(">> 0x%02x: 0x%02x\n", i, data);
    // }

    if (ret_val != ESP_OK)
    {
        printf("es8388 init fail\n");
        return 1;
    }
    printf("es8388 init success\n");
    return 0;
}

/**
 * @brief       Deinitialize the ES8388
 * @param       None
 * @retval      0 on successful initialization
 *              Other values are error codes
 */
esp_err_t es8388_deinit(void)
{
    int res = 0;
    res = es8388_write_reg(0x02, 0xFF);  /* Reset and suspend the ES8388 */
    return res;
}

/**
 * @brief       Set the ES8388 operating mode
 * @param       fmt Operating mode
 *    @arg         0 Philips standard I2S
 *    @arg         1 MSB (left-justified)
 *    @arg         2 LSB (right-justified)
 *    @arg      3, PCM/DSP
 * @param       len Data length
 *    @arg      0, 24bit
 *    @arg      1, 20bit
 *    @arg      2, 18bit
 *    @arg      3, 16bit
 *    @arg      4, 32bit
 * @retval      None
 */
void es8388_sai_cfg(uint8_t fmt, uint8_t len)
{
    fmt &= 0x03;
    len &= 0x07;    /* Clamp to the supported range */
    es8388_write_reg(23, (fmt << 1) | (len << 3));  /* R23 configures the ES8388 operating mode */
}

/**
 * @brief       Set headphone volume
 * @param       volume Volume (0-33)
 * @retval      None
 */
void es8388_hpvol_set(uint8_t volume)
{
    if (volume > 33)
    {
        volume = 33;
    }

    es8388_write_reg(0x2E, volume);
    es8388_write_reg(0x2F, volume);
}

/**
 * @brief       Set speaker volume
 * @param       volume Volume (0-33)
 * @retval      None
 */
void es8388_spkvol_set(uint8_t volume)
{
    if (volume > 33)
    {
        volume = 33;
    }

    es8388_write_reg(0x30, volume);
    es8388_write_reg(0x31, volume);
}

/**
 * @brief       Set 3D surround sound
 * @param       depth 3D intensity from 0 (off) to 7 (strongest)
 * @retval      None
 */
void es8388_3d_set(uint8_t depth)
{
    depth &= 0x7;       /* Clamp to the supported range */
    es8388_write_reg(0x1D, depth << 2);    /* R7 configures 3D surround sound */
}

/**
 * @brief       Configure the ES8388 DAC and ADC
 * @param       dacen DAC enable (1) or disable (0)
 * @param       adcen ADC enable (1) or disable (0)
 * @retval      None
 */
void es8388_adda_cfg(uint8_t dacen, uint8_t adcen)
{
    uint8_t tempreg = 0;

    tempreg |= !dacen << 0;
    tempreg |= !adcen << 1;
    tempreg |= !dacen << 2;
    tempreg |= !adcen << 3;
    es8388_write_reg(0x02, tempreg);
}

/**
 * @brief       Configure ES8388 DAC output channels
 * @param       o1en Enable (1) or disable (0) channel 1
 * @param       o2en Enable (1) or disable (0) channel 2
 * @retval      None
 */
void es8388_output_cfg(uint8_t o1en, uint8_t o2en)
{
    uint8_t tempreg = 0;
    tempreg |= o1en * (3 << 4);
    tempreg |= o2en * (3 << 2);
    es8388_write_reg(0x04, tempreg);
}

/**
 * @brief       Set the ES8388 microphone PGA gain
 * @param       gain 0-8 for 0-24 dB in 3 dB steps
 * @retval      None
 */
void es8388_mic_gain(uint8_t gain)
{
    gain &= 0x0F;
    gain |= gain << 4;
    es8388_write_reg(0x09, gain);       /* R9 sets left and right PGA gain */
}

/**
 * @brief       Configure ES8388 automatic level control (ALC)
 * @param       sel
 *   @arg         0 Disable ALC
 *   @arg         1 Right channel ALC
 *   @arg         2 Left channel ALC
 *   @arg         3 Stereo ALC
 * @param       maxgain 0-7 for -6.5 to +35.5 dB
 * @param       minigain 0-7 for -12 to +30 dB in 6 dB steps
 * @retval      None
 */
void es8388_alc_ctrl(uint8_t sel, uint8_t maxgain, uint8_t mingain)
{
    uint8_t tempreg = 0;
    tempreg = sel << 6;
    tempreg |= (maxgain & 0x07) << 3;
    tempreg |= mingain & 0x07;
    es8388_write_reg(0x12, tempreg);     /* R18 configures ALC */
}

/**
 * @brief       Configure the ES8388 ADC output channels
 * @param       in Input channel
 *    @arg         0 Channel 1 input
 *    @arg         1 Channel 2 input
 * @retval      None
 */
void es8388_input_cfg(uint8_t in)
{
    es8388_write_reg(0x0A, (5 * in) << 4);   /* Select INPUT1 for the left and right ADC1 input channels */
}

void es8388_set_voice_mute(bool enable) {
    if (enable) {
        es8388_write_reg(0x19, 0x26);
    } else {
        es8388_write_reg(0x19, 0x22);
    }
}

#if 1
i2c_obj_t i2c0_master;
esp_err_t es8388_duplex_mode_init(void)
{
    // Initialize the ES8388
    if (es8388_init() != 0) {
        return ESP_FAIL;
    }
    
    // Enable the DAC and ADC together
    es8388_adda_cfg(1, 1);          
    
    // Configure the inputs
    es8388_input_cfg(3);            // Enable the input channels
    es8388_mic_gain(8);             // Set microphone gain
    es8388_alc_ctrl(3, 4, 4);       // ALC control
    
    // Configure the output
    es8388_output_cfg(1, 1);        // Select DAC output channels
    es8388_hpvol_set(20);           // Set headphone volume
    // es8388_spkvol_set(spk_volume);  // Set speaker volume to 5
    es8388_set_voice_mute(true);
    
    // Common settings
    es8388_sai_cfg(0, 3);           // Philips standard with 16-bit samples
    
    // Initialize I2S
    esp_err_t res = i2s_init();
    i2s_set_samplerate_bits_sample(ES8388_SAMPLE_RATE, I2S_BITS_PER_SAMPLE_16BIT);
    // printf("i2s init res: %x\n", res);
    
    vTaskDelay(100);
    return ESP_OK;
}


#endif