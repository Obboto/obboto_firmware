file(GLOB application
        "../application/*.c"
        "../application/file_index/*.c"
        "../application/file_index/*.cpp"
        "../application/app_alarm/*.c"
        "../application/app_alarm/*.cpp"
        "../application/mqtt/*.cpp"
        "../application/pir/*.cpp")

file(GLOB ws2812_spi
        "../bsp/*.c")

file(GLOB bsp
        "../bsp/spi_driver_ws2812/*.c"
        ${ws2812_spi})

idf_component_register(
    SRCS
    "main.c"
    ${application}
    ${bsp}
    "../components/gifdec/gifdec.c"
    "../components/mod_led/mod_led.c"
    "../components/mod_button/mod_button.c"
    "../components/ulog/ulog.c"
    "../components/lodepng/lodepng.c"

    INCLUDE_DIRS
    "./"
    "../application/"
    "../application/file_index/"
    "../application/app_alarm/"
    "../application/mqtt/"
    "../application/pir/"
    "../bsp/"
    "../bsp/spi_driver_ws2812/"
    "../components/gifdec/"
    "../components/tinymp3/"
    "../components/mod_led/"
    "../components/mod_button/"
    "../components/ulog/"
    "../components/lodepng/"
)

# Set the C++ standard
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Set compiler options
target_compile_options(${COMPONENT_LIB} PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions>
    $<$<COMPILE_LANGUAGE:CXX>:-fno-rtti>
)

add_definitions(-w)

