cmake_minimum_required(VERSION 3.13)

include(pico_sdk_import.cmake)

project(511-weather-station)

set(CMAKE_C_STANDARD 11)

pico_sdk_init()

add_executable(511-weather-station
    main.c
    api-callbacks.c
    api-parser/api-parser.c
    clock/clock.c
    weather/weather.c
    ui/ui.c
    platform/platform.c
    middleware/middleware.c
)

target_include_directories(511-weather-station PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
    api-parser
    clock
    weather
    ui
    middleware
    platform
    interfaces
    ../libs/api/include
    ../libs/stdio-text-protocol/include
    ../libs/interfaces
    ../libs/bme280-driver
    ../libs/ili9341/include
    ../libs/display/include
)

target_link_libraries(511-weather-station
    api
    stdio_text_protocol
    pif
    mif
    bme280_driver
    ili9341
    display
    hardware_i2c
    hardware_spi
    pico_stdlib
)

pico_enable_stdio_usb(511-weather-station 1)
pico_enable_stdio_uart(511-weather-station 0)

pico_add_extra_outputs(511-weather-station)

add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../libs/api libs/api)
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../libs/stdio-text-protocol libs/stdio-text-protocol)
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../libs/interfaces libs/interfaces)
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../libs/bme280-driver libs/bme280-driver)
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../libs/ili9341 libs/ili9341)
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../libs/display libs/display)
