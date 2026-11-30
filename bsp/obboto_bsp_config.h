#pragma once


// sdcard
#define SDCARD_MOUNT_POINT "/sdcard"
#define SDCARD_CLK       12
#define SDCARD_CMD       9
#define SDCARD_D0        10
#define SDCARD_D1        11
#define SDCARD_D2        3 
#define SDCARD_D3        13

// screen led
#define SCREEN_WIDTH        83
#define SCREEN_HRIGHT       35
#define SCREEN_LED_AMOUNT       2905

#define SCREEN_GROUP_1_LED_NUM  695
#define SCREEN_GROUP_2_LED_NUM  695
#define SCREEN_GROUP_3_LED_NUM  715
#define SCREEN_GROUP_4_LED_NUM  800

#define SCREEN_LED_OUT_NUM      4
#define SCREEN_LED_OUT1        15
#define SCREEN_LED_OUT2        16
#define SCREEN_LED_OUT3        17
#define SCREEN_LED_OUT4        18

// logo led
#define LOGO_LED_OUT        2
#define LOGO_LED_AMOUNT        6

// uart
#define DEBUG_UART_TX       43
#define DEBUG_UART_RX       44

// pir
#define PIR_SENSOR_AMOUNT      2

#define PIR_1_PIN    5
#define PIR_2_PIN    6
#define PIR_1_ADJ    7
#define PIR_2_ADJ    8
//#define PIR_3_PIN    7 //has been abandoned

// gsensor
#define GSENSOR_INT1_PIN_118    20
#define GSENSOR_INT1_PIN_OLD    47

// reset buttoon
#define RESET_BUTTON_PIN          1

// es8388
#define ES8388_I2C_ADDR             0x22                /* The ES8388 device address is fixed at 0x20 */

#define ES8388_I2S_NUM                 (I2S_NUM_0)      /* I2S port */
#define ES8388_I2S_BCK_IO              (41)             /* Set the serial clock pin (ES8388_SCLK) */
#define ES8388_I2S_WS_IO               (39)             /* Set the left/right channel clock pin (ES8388_LRCK) */
#define ES8388_I2S_DO_IO               (40)             /* ES8388_SDOUT */
#define ES8388_I2S_DI_IO               (38)             /* ES8388_SDIN */
#define ES8388_IS2_MCLK_IO             (42)             /* ES8388_MCLK */
#define ES8388_SAMPLE_RATE             (44100)          /* Sample rate */

#define QMA6100P_ADDR                  0x12      /* QMA6100P address */
