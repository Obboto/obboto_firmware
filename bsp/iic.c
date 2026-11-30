
#include "iic.h"

static const char *TAG = "IIC";
static bool i2c_initialized[I2C_NUM_MAX] = {false, false};  // Initialization flag
i2c_obj_t iic_master[I2C_NUM_MAX];  /* Define separate I2C control blocks for I2C0 and I2C1 */

/**
 * @brief       Initialize I2C
 * @param       iic_port I2C port (I2C_NUM_0 or I2C_NUM_1)
 * @retval      I2C control block for port 0 or 1
 */
i2c_obj_t iic_init(uint8_t iic_port)
{
    uint8_t i = (iic_port == I2C_NUM_0) ? 0 : 1;
    
    // Return immediately if already initialized
    if (i2c_initialized[i]) {
        return iic_master[i];
    }
    
    iic_master[i].port = iic_port;
    iic_master[i].init_flag = ESP_FAIL;

    // Configure the pins
    if (iic_port == I2C_NUM_0) {
        iic_master[i].scl = IIC0_SCL_GPIO_PIN;
        iic_master[i].sda = IIC0_SDA_GPIO_PIN;
    } else {
        iic_master[i].scl = IIC1_SCL_GPIO_PIN;
        iic_master[i].sda = IIC1_SDA_GPIO_PIN;
    }

    i2c_config_t iic_config_struct = {
        .mode = I2C_MODE_MASTER,
        .sda_io_num = iic_master[i].sda,
        .scl_io_num = iic_master[i].scl,
        .sda_pullup_en = GPIO_PULLUP_ENABLE,
        .scl_pullup_en = GPIO_PULLUP_ENABLE,
        .master.clk_speed = IIC_FREQ,
    };

    esp_err_t ret = i2c_param_config(iic_master[i].port, &iic_config_struct);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "I2C parameter config failed: %d", ret);
        return iic_master[i];
    }

    // Install the driver only during the first initialization
    if (!i2c_initialized[i]) {
        iic_master[i].init_flag = i2c_driver_install(iic_master[i].port,
                                                    iic_config_struct.mode,
                                                    I2C_MASTER_RX_BUF_DISABLE,
                                                    I2C_MASTER_TX_BUF_DISABLE,
                                                    0);
        
        if (iic_master[i].init_flag != ESP_OK) {
            ESP_LOGE(TAG, "I2C driver install failed: %d", iic_master[i].init_flag);
            return iic_master[i];
        }
        
        i2c_initialized[i] = true;
        ESP_LOGI(TAG, "I2C%d initialized successfully", i);
    }

    return iic_master[i];
}

/**
 * @brief       Read or write data over I2C
 * @param       self Device control block
 * @param       addr Device address
 * @param       n Number of bytes
 * @param       bufs Data to transmit or buffer for received data
 * @param       flags Read and write flags
 * @retval      None
 */
esp_err_t i2c_transfer(i2c_obj_t *self, uint16_t addr, size_t n, i2c_buf_t *bufs, unsigned int flags)
{
    int data_len = 0;
    esp_err_t ret = ESP_FAIL;

    i2c_cmd_handle_t cmd = i2c_cmd_link_create();                                                       /* Create a command link and append the data to send to the peripheral */

    /* Set flags according to the device timing to choose the appropriate operations below */
    if (flags & I2C_FLAG_WRITE)
    {
        i2c_master_start(cmd);                                                                          /* START condition */
        i2c_master_write_byte(cmd, addr << 1, ACK_CHECK_EN);                                            /* Peripheral address and write bit */
        i2c_master_write(cmd, bufs->buf, bufs->len, ACK_CHECK_EN);                                      /* len data bytes */
        data_len += bufs->len; 
        --n;
        ++bufs;
    }

    i2c_master_start(cmd);                                                                              /* START condition */
    i2c_master_write_byte(cmd, addr << 1 | (flags & I2C_FLAG_READ), ACK_CHECK_EN);                      /* Peripheral address and read/write bit */

    for (; n--; ++bufs)
    {
        if (flags & I2C_FLAG_READ)
        {
            i2c_master_read(cmd, bufs->buf, bufs->len, n == 0 ? I2C_MASTER_LAST_NACK : I2C_MASTER_ACK); /* Read data */
        }
        else
        {
            if (bufs->len != 0)
            {
                i2c_master_write(cmd, bufs->buf, bufs->len, ACK_CHECK_EN);                              /* len data bytes */
            }
        }
        data_len += bufs->len;
    }

    if (flags & I2C_FLAG_STOP)
    {
        i2c_master_stop(cmd);                                                                           /* STOP condition */
    }

    ret = i2c_master_cmd_begin(self->port, cmd, 100 * (1 + data_len) / portTICK_PERIOD_MS);             /* Have the I2C controller execute the command link */
    i2c_cmd_link_delete(cmd);                                                                           /* Free the command link resources */

    return ret;
}
