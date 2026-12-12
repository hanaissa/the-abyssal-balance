cmake_minimum_required(VERSION 3.13)

set(PICO_BOARD pico CACHE STRING "Pico board for the drain GPIO test")
include("${PICO_SDK_PATH}/external/pico_sdk_import.cmake")
project(DrainGpio_Test C CXX ASM)
pico_sdk_init()

add_executable(DrainGpio_Test main.c)
target_include_directories(DrainGpio_Test PRIVATE ../../include)
target_link_libraries(DrainGpio_Test PRIVATE pico_stdlib)
pico_enable_stdio_usb(DrainGpio_Test 0)
pico_enable_stdio_uart(DrainGpio_Test 0)
pico_add_extra_outputs(DrainGpio_Test)
