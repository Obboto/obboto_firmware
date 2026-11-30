#include "qma6100p.h"
#include "iic.h"
#include "driver/gpio.h"
#include "olog.h"
#include "obboto_bsp_config.h"

i2c_obj_t qma6100p_i2c_master;

/**
 * @brief       Read a QMA6100P register
 */
esp_err_t qma6100p_register_read(const uint8_t reg, uint8_t *data, const size_t len)
{
    uint8_t memaddr_buf[1];
    memaddr_buf[0]  = reg;

    i2c_buf_t bufs[2] = {
        {.len = 1, .buf = memaddr_buf},
        {.len = len, .buf = data},
    };

    return i2c_transfer(&qma6100p_i2c_master, QMA6100P_ADDR, 2, bufs, I2C_FLAG_WRITE | I2C_FLAG_READ | I2C_FLAG_STOP);
}

/**
 * @brief       Write a QMA6100P register
 */
static esp_err_t qma6100p_register_write_byte(uint8_t reg, uint8_t data)
{
    uint8_t memaddr_buf[1];
    memaddr_buf[0]  = reg;

    i2c_buf_t bufs[2] = {
        {.len = 1, .buf = memaddr_buf},
        {.len = 1, .buf = &data},
    };

    return i2c_transfer(&qma6100p_i2c_master, QMA6100P_ADDR, 2, bufs, I2C_FLAG_STOP);
}

/**
 * @brief       Initialize tap detection
 */
esp_err_t qma6100p_tap_init(void)
{
    //Soft-reset the chip
    (qma6100p_register_write_byte(0x36, 0xB6));
    vTaskDelay(pdMS_TO_TICKS(20));
    (qma6100p_register_write_byte(0x36, 0x00));
    vTaskDelay(pdMS_TO_TICKS(20));
    
    //Select active mode and a high output data rate
    (qma6100p_register_write_byte(0x11, 0x80));
    vTaskDelay(pdMS_TO_TICKS(10));
    
    //Clear any pending interrupt status
    uint8_t temp;
    qma6100p_register_read(0x09, &temp, 1);
    qma6100p_register_read(0x0A, &temp, 1);
    qma6100p_register_read(0x0B, &temp, 1);
    
    //Configure tap thresholds and timing for better double-tap sensitivity
    (qma6100p_register_write_byte(0x2B, 0x17));  // Lower the threshold and enable all three axes
    vTaskDelay(pdMS_TO_TICKS(5));
    (qma6100p_register_write_byte(0x1E, 0x08));  // Lower the tap quiet threshold
    vTaskDelay(pdMS_TO_TICKS(5));
    (qma6100p_register_write_byte(0x2A, 0x02));  // Shorten the tap duration
    vTaskDelay(pdMS_TO_TICKS(5));
    (qma6100p_register_write_byte(0x0D, 0x10));  // Shorten the quiet period to allow faster double taps
    vTaskDelay(pdMS_TO_TICKS(5));
    
    //Enable tap interrupts
    (qma6100p_register_write_byte(0x16, 0xB0));  // S_TAP|D_TAP|T_TAP
    vTaskDelay(pdMS_TO_TICKS(5));
    
    //Route the tap interrupt to INT1
    (qma6100p_register_write_byte(0x19, 0xB0));  // S_TAP|D_TAP|T_TAP -> INT1
    vTaskDelay(pdMS_TO_TICKS(5));
    
    return ESP_OK;
}

/**
 * @brief       Initialize the QMA6100P
 */
esp_err_t qma6100p_init(void)
{
    qma6100p_i2c_master = iic_init(I2C_NUM_0);
    
    // Software reset
    (qma6100p_register_write_byte(QMA6100P_REG_RESET, QMA6100P_RESET));
    vTaskDelay(pdMS_TO_TICKS(10));
    (qma6100p_register_write_byte(QMA6100P_REG_RESET, QMA6100P_RESET_END));
    vTaskDelay(pdMS_TO_TICKS(20));
    
    // Configure the operating mode and data rate
    (qma6100p_register_write_byte(QMA6100P_REG_POWER_MANAGE, QMA6100P_MCLK_51_2K | 0x80));
    vTaskDelay(pdMS_TO_TICKS(10));
    
    // Initialize tap detection
    (qma6100p_tap_init());
    
    return ESP_OK;
}