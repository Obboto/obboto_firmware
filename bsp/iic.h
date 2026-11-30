/*
 * @Date: 2024-11-18 18:46:57
 * @LastEditTime: 2024-11-18 18:48:04
 * @Description: Default file header. Set customMade in koroFileHeader (configuration at https://github.com/OBKoro1/koro1FileHeader/wiki/%E9%85%8D%E7%BD%AE)
 */

#ifndef __IIC_H
#define __IIC_H

#include "driver/gpio.h"
#include "driver/i2c.h"
#include "esp_err.h"
#include "esp_log.h"

/* I2C control block */
typedef struct _i2c_obj_t {
    i2c_port_t port;
    gpio_num_t scl;
    gpio_num_t sda;
    esp_err_t init_flag;
} i2c_obj_t;

/* Read/write data structure */
typedef struct _i2c_buf_t {
    size_t len;
    uint8_t *buf;
} i2c_buf_t;

extern i2c_obj_t iic_master[I2C_NUM_MAX];

/* Read/write flags */
#define I2C_FLAG_READ                   (0x01)                                                          /* Read flag */
#define I2C_FLAG_STOP                   (0x02)                                                          /* Stop flag */
#define I2C_FLAG_WRITE                  (0x04)                                                          /* Write flag */

/* Pin and bus configuration */
#define IIC0_SDA_GPIO_PIN               GPIO_NUM_14                                                     /* I2C0 SDA pin */
#define IIC0_SCL_GPIO_PIN               GPIO_NUM_21                                                     /* I2C0 SCL pin */
#define IIC1_SDA_GPIO_PIN               GPIO_NUM_5                                                      /* I2C1 SDA pin */
#define IIC1_SCL_GPIO_PIN               GPIO_NUM_4                                                      /* I2C1 SCL pin */
#define IIC_FREQ                        400000                                                          /* I2C bus frequency */
#define I2C_MASTER_TX_BUF_DISABLE       0                                                               /* The I2C controller does not need a buffer in master mode */
#define I2C_MASTER_RX_BUF_DISABLE       0                                                               /* The I2C controller does not need a buffer in master mode */
#define ACK_CHECK_EN                    0x1                                                             /* The I2C controller checks for ACK from the peripheral */

/* Function declarations */
i2c_obj_t iic_init(uint8_t iic_port);                                                                   /* Initialize I2C */
esp_err_t i2c_transfer(i2c_obj_t *self, uint16_t addr, size_t n, i2c_buf_t *bufs, unsigned int flags);  /* Read or write data over I2C */

#endif
