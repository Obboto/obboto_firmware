
#include "esp_log.h"
#include "ws2812.h"
#include "led_strip_encoder.h"
#include "ws2812_driver_spi.h"
#include "led_strip_api.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "driver/spi_master.h"

const char *TAG = "ws2812";


static led_strip_handle_t led_strip = NULL;

static uint8_t Gamma[256];
                            // =  {0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
                            //     0,   0,   0,   0,   0,   0,   0,   0,   0,   1,   1,   1,   1,   1,   1,
                            //     1,   1,   1,   1,   1,   1,   2,   2,   2,   2,   2,   2,   2,   2,   3,
                            //     3,   3,   3,   3,   3,   4,   4,   4,   4,   5,   5,   5,   5,   5,   6,
                            //     6,   6,   6,   7,   7,   7,   8,   8,   8,   9,   9,   9,   10,  10,  10,
                            //     11,  11,  11,  12,  12,  13,  13,  13,  14,  14,  15,  15,  16,  16,  17,
                            //     17,  18,  18,  19,  19,  20,  20,  21,  21,  22,  22,  23,  24,  24,  25,
                            //     25,  26,  27,  27,  28,  29,  29,  30,  31,  31,  32,  33,  34,  34,  35,
                            //     36,  37,  38,  38,  39,  40,  41,  42,  42,  43,  44,  45,  46,  47,  48,
                            //     49,  50,  51,  52,  53,  54,  55,  56,  57,  58,  59,  60,  61,  62,  63,
                            //     64,  65,  66,  68,  69,  70,  71,  72,  73,  75,  76,  77,  78,  80,  81,
                            //     82,  84,  85,  86,  88,  89,  90,  92,  93,  94,  96,  97,  99,  100, 102,
                            //     103, 105, 106, 108, 109, 111, 112, 114, 115, 117, 119, 120, 122, 124, 125,
                            //     127, 129, 130, 132, 134, 136, 137, 139, 141, 143, 145, 146, 148, 150, 152,
                            //     154, 156, 158, 160, 162, 164, 166, 168, 170, 172, 174, 176, 178, 180, 182,
                            //     184, 186, 188, 191, 193, 195, 197, 199, 202, 204, 206, 209, 211, 213, 215,
                            //     218, 220, 223, 225, 227, 230, 232, 235, 237, 240, 242, 245, 247, 250, 252,
                            //     255};

static uint8_t screen_color_buffer[SCREEN_LED_AMOUNT * 3] = {0};
static const int screen_buffer_spi_size = 800 * 3 * 4 * 3;
static uint8_t* screen_buffer_spi;
// static uint8_t screen_buffer_spi[800 * 3 * 4 * 3] = {0};// Align all four lanes to 800 LEDs. SPI encoding triples the three bytes per LED.
static uint8_t screen_brightness = 3;  //Brightness range 2-5, with 5 the brightest
static uint8_t logo_brightness = 5;

static SemaphoreHandle_t _screen_sem = NULL;

static spi_device_handle_t qspi_dev;

struct ws2812_config_t {
    double red_gain;
    double green_gain;
    double blue_gain;

    float logo_red_gain;
    float logo_green_gain;
    float logo_blue_gain;

    float brightness_2;
    float brightness_3;
    float brightness_4;
    float brightness_5;
    float brightness_default;
};

static struct ws2812_config_t ws2812_config = {
    .red_gain = 0.5,
    .green_gain = 0.5,
    .blue_gain = 0.9,

    .logo_red_gain = 1.5 * 2,
    .logo_green_gain = 1.5,
    .logo_blue_gain = 1.5 ,

    .brightness_2 = 0.08f,
    .brightness_3 = 0.11f,
    .brightness_4 = 0.14f,
    .brightness_5 = 0.18f,
    .brightness_default = 0.056f,
};

//ESP-IDF 5.3 has no API here for setting the QSPI data2 and data3 idle levels. Patch the ESP-IDF SPI implementation.
//In spi_common.c, spicommon_bus_initialize_io configures the WP and HD pins. Set the second-to-last argument to true in esp_rom_gpio_connect_out_signal(bus_config->quadhd_io_num, spi_periph_signal[host].spihd_out, true, false);

esp_err_t ws2812_init(int factory_version) {
    double GammaValue = 2.2;
    if (factory_version < 118) {
        GammaValue = 2.598;
        logo_brightness = 3;

        ws2812_config.red_gain = 1;
        ws2812_config.green_gain = 1;
        ws2812_config.blue_gain = 1;

        ws2812_config.logo_red_gain = 1;
        ws2812_config.logo_green_gain = 1;
        ws2812_config.logo_blue_gain = 1;

        ws2812_config.brightness_2 = 0.02;
        ws2812_config.brightness_3 = 0.032;
        ws2812_config.brightness_4 = 0.056;
        ws2812_config.brightness_5 = 0.08;
    }
        
    for (int i = 0; i <= 0xFF; i++) {
        // Normalize to [0, 1]
        // Apply y = 255 * (xn ^ GammaValue)
        double y = 255.0 * pow((double)i / 255.0, GammaValue);
        // Convert to uint8_t within the range 0-255
        if (y < 0) y = 0;
        if (y > 255) y = 255;
        Gamma[i] = (uint8_t)(y + 0.5);// Round to the nearest integer
    }

    screen_buffer_spi = (uint8_t *)heap_caps_malloc(screen_buffer_spi_size, MALLOC_CAP_DMA);//| MALLOC_CAP_SPIRAM // DMA memory must be allocated in internal RAM

    spi_bus_config_t buscfg;
    spi_device_interface_config_t devcfg;
    memset(&buscfg, 0, sizeof(buscfg));
    memset(&devcfg, 0, sizeof(devcfg));

    ESP_LOGI(TAG, "Initializing bus SPI%d...", SPI3_HOST+1);
    buscfg.data0_io_num = SCREEN_LED_OUT4;
    buscfg.data1_io_num = SCREEN_LED_OUT3;
    buscfg.data2_io_num = SCREEN_LED_OUT2;
    buscfg.data3_io_num = SCREEN_LED_OUT1;
    buscfg.sclk_io_num = -1;
    buscfg.max_transfer_sz = screen_buffer_spi_size; //Must not exceed 32 KB
    buscfg.flags = SPICOMMON_BUSFLAG_QUAD;

    esp_err_t ret = spi_bus_initialize(SPI3_HOST, &buscfg, SPI_DMA_CH_AUTO);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "spi_bus_initialize failed: %s", esp_err_to_name(ret));
        return ret;
    }

    devcfg.clock_speed_hz = 2.857* 1000 * 1000;
    devcfg.mode = 0;
    devcfg.spics_io_num = -1;
    devcfg.queue_size = 4;
    devcfg.flags = SPI_DEVICE_HALFDUPLEX | SPI_DEVICE_NO_DUMMY;
    devcfg.clock_source = SPI_CLK_SRC_DEFAULT;

    ret = spi_bus_add_device(SPI3_HOST, &devcfg, &qspi_dev);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "spi_bus_add_device failed: %s", esp_err_to_name(ret));
        return ret;
    }

    led_strip = configure_led();

    _screen_sem = xSemaphoreCreateBinary();
    return ESP_OK;
}


//call it after memset screen_buffer_spi to 0
static void pack_12bit_to_QSPIbuffer(uint16_t input){
	static int buffer_pos = 0;
	static uint8_t half_byte = 0;
	if(buffer_pos >= screen_buffer_spi_size - 1){
		buffer_pos = 0;
		half_byte = 0;
	}
	if(half_byte){
		screen_buffer_spi[buffer_pos++] |= (uint8_t)((input&0x0F00)>> 8);
		screen_buffer_spi[buffer_pos++] |= (uint8_t)(input&0x00FF);
		half_byte = 0;
	}else{
		screen_buffer_spi[buffer_pos++] |= (uint8_t)((input&0x0FF0)>> 4);
		screen_buffer_spi[buffer_pos]   |= (uint8_t)((input&0x000F)<< 4);
		half_byte = 1;
	}
}

//16bit version
// static void pack_16bit_to_QSPIbuffer(uint16_t input) {
//     static int buffer_pos = 0;
//     if (buffer_pos >= screen_buffer_spi_size - 1) { // Prevent a buffer overrun
//         buffer_pos = 0;
//     }
//     screen_buffer_spi[buffer_pos++] = (input >> 8) & 0xFF; // Upper four bits
//     screen_buffer_spi[buffer_pos++] = input & 0xFF;         // Lower eight bits
// }

static void _screen_flush(void) {
    xSemaphoreTake(_screen_sem, pdMS_TO_TICKS(1000));

    //Map screen_buffer to screen_buffer_spi
    memset(screen_buffer_spi,0x0,screen_buffer_spi_size);
    for (int i = 0; i < 800; i++)
    {
        for (int j = 0; j < 24; j++)//RGB->24bit
        {
            uint16_t qspi_data = 0;
            if (i<695)
            {
                if(screen_color_buffer[0   +3*i+j/8] & 0x80 >>(j%8)){//CH3
                    qspi_data |= 0x008;//0x880->0x008
                    // qspi_data |= 0x0088;
                }else{
                    qspi_data |= 0x088;//0x800->0x088
                    // qspi_data |= 0x0888;//0x800->0x088
                }
                if(screen_color_buffer[2085+3*i+j/8] & 0x80 >>(j%8)){//CH2
                    qspi_data |= 0x004;//0x440->0x004
                    // qspi_data |= 0x0044;//0x440->0x004
                }else{
                    qspi_data |= 0x044;//0x400->0x044
                    // qspi_data |= 0x0444;//0x400->0x044
                }
            }else{
                qspi_data |= 0xCCC;//0x800->0x088
                // qspi_data |= 0x0CCCC;
            }

            if (i<715)
            {
                if(screen_color_buffer[4170+3*i+j/8] & 0x80 >>(j%8)){
                    qspi_data |= 0x220;
                    // qspi_data |= 0x2200;
                }else{
                    qspi_data |= 0x200;
                    // qspi_data |= 0x2000;
                }
            }if (i<800)//CH_0
            {
                if(screen_color_buffer[6315+3*i+j/8] & 0x80 >>(j%8)){//CH4
                    qspi_data |= 0x110;
                    // qspi_data |= 0x1100;
                }else{
                    qspi_data |= 0x100;
                    // qspi_data |= 0x1000;
                }    
            }   
            pack_12bit_to_QSPIbuffer(qspi_data);
            // pack_16bit_to_QSPIbuffer(qspi_data);              
        }     
    }

    //Transmit
    spi_transaction_t tx_conf;
    memset(&tx_conf, 0, sizeof(tx_conf));
    tx_conf.flags = SPI_TRANS_MODE_QIO;
    tx_conf.tx_buffer = screen_buffer_spi;
    tx_conf.length =screen_buffer_spi_size * 8;
    ESP_RETURN_ON_ERROR(spi_device_transmit(qspi_dev, &tx_conf), TAG, "transmit pixels by SPI failed");

    xSemaphoreGive(_screen_sem);
}

static float brightness2factor(uint8_t brightness) {
    switch (brightness) {
        case 2:  return ws2812_config.brightness_2;
        case 3:  return ws2812_config.brightness_3;
        case 4:  return ws2812_config.brightness_4;
        case 5:  return ws2812_config.brightness_5;
        default: return ws2812_config.brightness_default;
    }
}

void ws2812_screen_clear(uint8_t color[3]) {
    float factor = brightness2factor(screen_brightness);
    memset(screen_color_buffer, 0, sizeof(screen_color_buffer));
    for (int i = 0; i < SCREEN_LED_AMOUNT; i++) {
        // input color format: RGB, but ws2812 color format is GRB
        screen_color_buffer[i * 3 + 0] = Gamma[color[1]] * factor * ws2812_config.green_gain;
        screen_color_buffer[i * 3 + 1] = Gamma[color[0]] * factor * ws2812_config.red_gain;
        screen_color_buffer[i * 3 + 2] = Gamma[color[2]] * factor * ws2812_config.blue_gain;
    }
    _screen_flush();
}

void ws2812_screen_paint(const uint8_t *frame) {
    float factor = brightness2factor(screen_brightness);
    memset(screen_color_buffer, 0, sizeof(screen_color_buffer));
    for (int i = 0; i < SCREEN_LED_AMOUNT; i++) {
        // input color format: RGB, but ws2812 color format is GRB
        screen_color_buffer[i * 3 + 0] = Gamma[frame[i * 3 + 1]] * factor * ws2812_config.green_gain;
        screen_color_buffer[i * 3 + 1] = Gamma[frame[i * 3 + 0]] * factor * ws2812_config.red_gain;
        screen_color_buffer[i * 3 + 2] = Gamma[frame[i * 3 + 2]] * factor * ws2812_config.blue_gain;
    }
    _screen_flush();
}

void ws2812_screen_set_brightness(uint8_t brightness) {
    if (brightness >= 2 && brightness <= 5) {
        screen_brightness = brightness;
    }
}

uint8_t ws2812_screen_get_brightness(void) {
    return screen_brightness;
}

void ws2812_logo_set_brightness(uint8_t brightness) {
    if (brightness >= 2 && brightness <= 5) {
        logo_brightness = brightness;
    }
}

uint8_t ws2812_logo_get_brightness(void) {
    return logo_brightness;
}

void ws2812_logo_clear(uint8_t color[3]) {
    float factor = brightness2factor(logo_brightness);
    for (int i = 0; i < LOGO_LED_AMOUNT; i++) {
        led_strip_set_pixel(led_strip, i, Gamma[color[0]] * factor, Gamma[color[1]] * factor, Gamma[color[2]] * factor);
        }
    led_strip_refresh(led_strip);
}

void ws2812_logo_set_pixel(uint32_t index, uint8_t color[3]) {
    float factor = brightness2factor(logo_brightness);
    
    if (index < LOGO_LED_AMOUNT) {
        led_strip_set_pixel(led_strip, index, 
                           Gamma[color[0]] * factor * ws2812_config.logo_red_gain,
                           Gamma[color[1]] * factor * ws2812_config.logo_green_gain,
                           Gamma[color[2]] * factor * ws2812_config.logo_blue_gain);
        // Refresh the LED display
        led_strip_refresh(led_strip);
    }
}






