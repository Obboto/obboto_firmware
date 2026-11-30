#include "i2s.h"


/* Default I2S configuration */
#define I2S_CONFIG_DEFAULT() { \
    .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX | I2S_MODE_RX),      \
    .sample_rate = ES8388_SAMPLE_RATE,                                             \
    .bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT,                           \
    .channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT,                           \
    .communication_format = I2S_COMM_FORMAT_STAND_I2S,                      \
    .intr_alloc_flags = 0,                                                  \
    .dma_buf_count = 8,                                                     \
    .dma_buf_len = 256,                                                     \
    .use_apll = false                                                       \
}

/**
 * @brief       Initialize I2S
 * @param       None
 * @retval      ESP_OK on success or another error code on failure
 */
esp_err_t i2s_init(void)
{
    esp_err_t ret_val = ESP_OK;

    i2s_pin_config_t pin_config = {
        .bck_io_num = ES8388_I2S_BCK_IO,
        .ws_io_num = ES8388_I2S_WS_IO,
        .data_out_num = ES8388_I2S_DO_IO,
        .data_in_num = ES8388_I2S_DI_IO,
        .mck_io_num = ES8388_IS2_MCLK_IO,
    };
    
    i2s_config_t i2s_config = I2S_CONFIG_DEFAULT();
    i2s_config.sample_rate = ES8388_SAMPLE_RATE;
    i2s_config.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
    i2s_config.use_apll = true;
    ret_val |= i2s_driver_install(ES8388_I2S_NUM, &i2s_config, 0, NULL);
    ret_val |= i2s_set_pin(ES8388_I2S_NUM, &pin_config);
    ret_val |= i2s_zero_dma_buffer(ES8388_I2S_NUM);
    return ret_val;
}

/**
 * @brief       Start I2S transmission and reception
 * @param       None
 * @retval      None
 */
void i2s_trx_start(void)
{
    i2s_start(ES8388_I2S_NUM);
}

/**
 * @brief       Stop I2S transmission and reception
 * @param       None
 * @retval      None
 */
void i2s_trx_stop(void)
{
    i2s_stop(ES8388_I2S_NUM);
}

/**
 * @brief       Uninstall the I2S driver
 * @param       None
 * @retval      None
 */
void i2s_deinit(void)
{
    i2s_driver_uninstall(ES8388_I2S_NUM);
}

/**
 * @brief       Set the sample rate
 * @param       sampleRate Sample rate
 * @param       bits_sample Sample width in bits
 * @retval      None
 */
void i2s_set_samplerate_bits_sample(int samplerate,int bits_sample)
{
    i2s_set_clk(ES8388_I2S_NUM,samplerate,bits_sample,I2S_CHANNEL_STEREO);
}

/**
 * @brief       Transmit data over I2S
 * @param       buffer Start of the transmit buffer
 * @param       frame_size Amount of data to transmit
 * @retval      None
 */
size_t i2s_tx_write(uint8_t *buffer, uint32_t frame_size)
{
    size_t bytes_written;
    i2s_write(ES8388_I2S_NUM, buffer, frame_size, &bytes_written, 100);
    return bytes_written;
}

/**
 * @brief       Read data over I2S
 * @param       buffer Start of the receive buffer
 * @param       frame_size Amount of data to read
 * @retval      None
 */
size_t i2s_rx_read(uint8_t *buffer, uint32_t frame_size)
{
    size_t bytes_written;
    i2s_read(ES8388_I2S_NUM, buffer, frame_size, &bytes_written, 1000);
    return bytes_written;
}
