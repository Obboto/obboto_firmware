#ifndef _QMA6100P_H_
#define _QMA6100P_H_

#include "esp_err.h"
#include "driver/i2c.h"
#include "iic.h"

#ifdef __cplusplus
extern "C" {
#endif

// QMA6100P I2C address
#define QMA6100P_ADDR               0x12    // 7-bit address

// QMA6100P register addresses
#define QMA6100P_REG_CHIP_ID        0x00    // Chip ID register
#define QMA6100P_REG_INT_STATUS     0x0A    // Interrupt status register
#define QMA6100P_REG_RESET          0x36    // Reset register
#define QMA6100P_REG_POWER_MANAGE   0x11    // Power management register
#define QMA6100P_REG_INT_EN0        0x16    // Interrupt enable register 0
#define QMA6100P_REG_INT_MAP0       0x19    // INT1 mapping register
#define QMA6100P_REG_INT_MAP1       0x1A    // INT2 mapping register
#define QMA6100P_REG_TAP_QUIET_DUR  0x0D    // Quiet duration
#define QMA6100P_REG_TAP_QUIET_TH   0x1E    // Quiet threshold
#define QMA6100P_REG_TAP_DUR        0x2A    // Tap duration
#define QMA6100P_REG_TAP_TH         0x2B    // Tap threshold and axis selection

// QMA6100P configuration values
#define QMA6100P_RESET              0xB6    // Reset value
#define QMA6100P_RESET_END          0x00    // Reset release value
#define QMA6100P_MCLK_51_2K         0x04    // 51.2 kHz clock

// Tap types
typedef enum {
    QMA6100P_NO_TAP = 0,
    QMA6100P_SINGLE_TAP = 0x80,    // 0x0A<7>
    QMA6100P_DOUBLE_TAP = 0x20,    // 0x0A<5>
    QMA6100P_TRIPLE_TAP = 0x10,    // 0x0A<4>
} qma6100p_tap_type_t;

// External variable declarations
extern i2c_obj_t qma6100p_i2c_master;

// Function declarations
esp_err_t qma6100p_init(void);
esp_err_t qma6100p_tap_init(void);
qma6100p_tap_type_t qma6100p_get_tap_type(void);
esp_err_t qma6100p_register_read(const uint8_t reg, uint8_t *data, const size_t len);

#ifdef __cplusplus
}
#endif

#endif /* _QMA6100P_H_ */