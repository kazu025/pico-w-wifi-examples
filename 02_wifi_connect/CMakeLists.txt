cmake_minimum_required(VERSION 3.13)

include($ENV{PICO_SDK_PATH}/pico_sdk_import.cmake)

project(wifi_connect C CXX ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

pico_sdk_init()

add_executable(wifi_connect
    main.c
)

target_include_directories(wifi_connect PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
)

target_link_libraries(wifi_connect
    pico_stdlib
    pico_cyw43_arch_lwip_poll # Wi-FiドライバとlwIPをポーリング方式で使用するためのライブラリ
)

pico_enable_stdio_usb(wifi_connect 1)
pico_enable_stdio_uart(wifi_connect 1)

pico_add_extra_outputs(wifi_connect)