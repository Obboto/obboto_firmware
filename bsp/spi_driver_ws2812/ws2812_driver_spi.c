/*
 * @Date: 2024-12-03 10:22:32
 * @LastEditTime: 2024-12-03 11:11:03
 * @Description: Default file header. Set customMade in koroFileHeader (configuration at https://github.com/OBKoro1/koro1FileHeader/wiki/%E9%85%8D%E7%BD%AE)
 */
#include "ws2812_driver_spi.h"
#include "esp_log.h"
#include "led_strip_spi_dev.c"
// static const char *TAG = "ws2812";

led_strip_handle_t configure_led(void){
    //LED strip configuration
    led_strip_config_t strip_config = {
        .strip_gpio_num = LED_CONTROL_GPIO_PIN,//MOSI---IO42
        .max_leds = LED_CONTROL_COUNT,
        .led_model = LED_MODEL_WS2812,
        .color_component_format = {
            .format = {
                .r_pos = 1,
                .g_pos = 0,
                .b_pos = 2,
                .num_components = 3,
            },
        },
        .flags = {
            .invert_out = false,
        }
    };

    led_strip_spi_config_t spi_config = {
        .clk_src = SPI_CLK_SRC_DEFAULT,
        .spi_bus = SPI2_HOST,
        .flags = {
            .with_dma = true,//Use DMA
        }
    };

    // LED Strip object handle
    led_strip_handle_t led_strip;
    ESP_ERROR_CHECK(led_strip_new_spi_device(&strip_config, &spi_config, &led_strip));
    ESP_LOGI(TAG, "Created LED strip object with SPI backend");
    return led_strip;
}