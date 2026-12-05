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
)

target_compile_options(satellite PRIVATE -Wall -Wextra)

target_link_libraries(satellite
    pico_stdlib
    pico_multicore
    hardware_i2c
    hardware_pwm
    hardware_clocks
)

# Serial over the USB cable, not the UART pins
pico_enable_stdio_usb(satellite 1)
pico_enable_stdio_uart(satellite 0)

pico_add_extra_outputs(satellite)
