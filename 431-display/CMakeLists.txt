cmake_minimum_required(VERSION 3.15)

set(PICO_BOARD pico)
include(pico_sdk_import.cmake)
project(431_display)
pico_sdk_init()

add_compile_options(-Wall)
add_compile_definitions(PICO_STDIO_USB_STDOUT_TIMEOUT_US=10000)

add_subdirectory(../libs/stdio-text-protocol stdio-text-protocol)
add_subdirectory(../libs/api api)
add_subdirectory(../libs/interfaces interfaces)
add_subdirectory(../libs/ili9341 ili9341)
add_subdirectory(../libs/display display)

add_library(platform STATIC platform/platform.c)
target_include_directories(platform PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
# pif PUBLIC: pif_t лежит в открытом platform.h, поэтому заголовки
# interfaces должны быть видны всем, кто подключает platform.h
target_link_libraries(platform PUBLIC pif PRIVATE hardware_spi pico_stdlib)

add_library(middleware STATIC middleware/middleware.c)
target_include_directories(middleware PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(middleware PUBLIC ili9341 pif display)

add_executable(${PROJECT_NAME}
    main.c
    api-callbacks.c
    api-parser/api-parser.c
    ui/ui.c
)
target_include_directories(${PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(${PROJECT_NAME} PRIVATE api platform middleware ili9341 display pif pico_stdlib)

pico_enable_stdio_usb(${PROJECT_NAME} 1)
pico_enable_stdio_uart(${PROJECT_NAME} 0)
pico_add_extra_outputs(${PROJECT_NAME})
