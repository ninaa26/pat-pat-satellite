cmake_minimum_required(VERSION 3.13)

set(PICO_BOARD pico2_w CACHE STRING "Board")
include(pico_sdk_import.cmake)

project(satellite C CXX ASM)
pico_sdk_init()

add_executable(satellite
    src/main.c
    src/motor.c
    src/sensors.c
    src/foc_math.c
    src/pointing.c
    src/eyes.c
    src/servos.c
    src/wings.c
    src/link.c
    src/selftest.c
)

target_compile_options(satellite PRIVATE -Wall -Wextra)

target_link_libraries(satellite
    pico_stdlib
    pico_multicore
    hardware_i2c
    hardware_pwm
    hardware_clocks
)

# Wi-Fi to the ground station (link.c), on boards with the radio. lwipopts.h is in src/.
target_include_directories(satellite PRIVATE ${CMAKE_CURRENT_LIST_DIR}/src)
if (PICO_CYW43_SUPPORTED)
    target_sources(satellite PRIVATE src/dhcpserver.c)
    target_link_libraries(satellite pico_cyw43_arch_lwip_poll)
    target_compile_definitions(satellite PRIVATE LINK_HAS_WIFI=1 CYW43_HOST_NAME="patpat")
    # To join your own network instead of making one: copy wifi.example.cmake to wifi.local.cmake (kept out of git)
    include(${CMAKE_CURRENT_LIST_DIR}/wifi.local.cmake OPTIONAL)
    if (WIFI_SSID)
        target_compile_definitions(satellite PRIVATE WIFI_SSID="${WIFI_SSID}" WIFI_PASSWORD="${WIFI_PASSWORD}")
    endif()
else()
    target_compile_definitions(satellite PRIVATE LINK_HAS_WIFI=0)
endif()

# Serial over the USB cable, not the UART pins
pico_enable_stdio_usb(satellite 1)
pico_enable_stdio_uart(satellite 0)

pico_add_extra_outputs(satellite)
