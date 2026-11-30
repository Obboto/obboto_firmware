# OBBOTO Firmware

ESP-IDF firmware for the OBBOTO ESP32-S3 board. This is the `1.2.3` master code line. It includes the LED display, audio playback, alarms, motion and temperature monitoring, SD-card resources, and BluFi Wi-Fi provisioning.

## Requirements

- An OBBOTO ESP32-S3 board with a compatible flash layout and an SD card. Use the media layout expected by the enabled display and audio features.
- [ESP-IDF 5.3 for ESP32-S3](https://docs.espressif.com/projects/esp-idf/en/v5.3/esp32s3/get-started/).

Check the pin map in [`bsp/obboto_bsp_config.h`](bsp/obboto_bsp_config.h). The original QSPI LED driver relies on specific SPI idle-level and pin signal behavior described in [`bsp/ws2812.c`](bsp/ws2812.c).

## Build and flash

From an ESP-IDF terminal, run the following commands. Replace `PORT` with your board's serial port.

~~~sh
idf.py build
idf.py -p PORT flash monitor
~~~

The ESP32-S3 target is set in `sdkconfig`. [The partition table](partitions_singleapp_large.csv) has a factory partition and two 2 MiB OTA slots.

## Wi-Fi and backend configuration

On a device without saved Wi-Fi settings, the firmware opens BluFi provisioning. A device with saved settings tries to reconnect to Wi-Fi.

The published factory configuration starts with empty service endpoints. Local startup and Wi-Fi provisioning run without a backend. To enable device authentication, MQTT, and automatic resource downloads, configure a compatible service through the `DEVICE_INFO/factory_config` record in NVS. See the fields read by [`application/system_manage.c`](application/system_manage.c). Use your own service addresses and per-device credentials.

A firmware flash can leave existing NVS settings in place. Use fresh NVS for a separate deployment.

## Layout

| Path | Contents |
| --- | --- |
| `main/` | Startup and ESP-IDF build configuration |
| `bsp/` | Board hardware configuration and drivers |
| `application/` | Firmware features, provisioning, and optional backend integration |
| `components/` | Checked-in support libraries |

## License

Project-specific code is made available under the [PolyForm Noncommercial License 1.0.0](LICENSE). See the [third-party notices](third_party/README.md) for the licenses covering the bundled support code.
