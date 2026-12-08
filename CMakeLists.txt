# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.3.1)
set(toolchainVersion 15_2_Rel1)
set(picotoolVersion 2.3.1)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
set(PICO_BOARD pico CACHE STRING "Board type")

cmake_minimum_required(VERSION 3.13)
option(ABYSSAL_USE_PICO_SDK "Build against the Raspberry Pi Pico SDK" OFF)
if(ABYSSAL_USE_PICO_SDK)
    if(NOT DEFINED PICO_SDK_PATH AND DEFINED ENV{PICO_SDK_PATH})
        set(PICO_SDK_PATH "$ENV{PICO_SDK_PATH}")
    endif()
    if(NOT DEFINED PICO_SDK_PATH)
        message(FATAL_ERROR "Set PICO_SDK_PATH when ABYSSAL_USE_PICO_SDK=ON")
    endif()
    # SDK import must precede project() so CMake selects the Pico toolchain.
    include("${PICO_SDK_PATH}/external/pico_sdk_import.cmake")
    project(AbyssalBalance C CXX ASM)
    pico_sdk_init()
else()
    project(AbyssalBalance C)
endif()
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
add_subdirectory(drivers/camera)
set(ABYSSAL_SOURCES
    src/StateMachine.c
    drivers/rfid/RC522.c drivers/water/WaterLevel.c
    drivers/potentiometer/Potentiometer.c
    drivers/motor/L298N.c drivers/motor/Pump.c
    drivers/display/LCD1602.c drivers/buttons/Buttons.c
    drivers/uv/UV_LED.c
    # NOT IN CURRICULUM: Stage 4A approved shared production USB/CRC transport and OCR1 parser.
    drivers/camera/CameraTransport.c camera_preview/response.c)
add_library(abyssal_core ${ABYSSAL_SOURCES})
target_include_directories(abyssal_core PUBLIC include src camera_preview
    drivers/rfid drivers/water drivers/potentiometer drivers/motor
    drivers/display drivers/buttons drivers/uv)
target_link_libraries(abyssal_core PUBLIC abyssal_camera)
add_executable(abyssal_balance src/main.c)
target_link_libraries(abyssal_balance PRIVATE abyssal_core)
if(ABYSSAL_USE_PICO_SDK)
    target_compile_definitions(abyssal_core PRIVATE ABYSSAL_USE_PICO_SDK=1)
    # Existing approved USB stdio routing also applies while compiling the coordinator library.
    pico_enable_stdio_usb(abyssal_core 1)
    pico_enable_stdio_uart(abyssal_core 0)
    # NOT IN CURRICULUM: Stage 2 approved existing pico-mfrc522 dependency for card reads.
    target_sources(abyssal_core PRIVATE third_party/pico-mfrc522/mfrc522.c)
    target_include_directories(abyssal_core PRIVATE third_party/pico-mfrc522)
    # NOT IN CURRICULUM: Stage 2 approved existing hardware_spi linkage for RC522 reads.
    target_link_libraries(abyssal_core PUBLIC pico_stdlib hardware_adc hardware_i2c hardware_spi hardware_pwm)
    target_link_libraries(abyssal_balance PRIVATE pico_stdlib)
    # GP0/GP1 are camera data, so application diagnostics must use USB.
    pico_enable_stdio_usb(abyssal_balance 1)
    pico_enable_stdio_uart(abyssal_balance 0)
    pico_add_extra_outputs(abyssal_balance)
endif()
if(NOT ABYSSAL_USE_PICO_SDK)
    target_compile_definitions(abyssal_core PRIVATE ABYSSAL_USE_PICO_SDK=0)
endif()
option(ABYSSAL_BUILD_TESTS "Build repository tests when present" ON)
if(ABYSSAL_BUILD_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
    enable_testing()
    add_subdirectory(tests)
endif()
option(ABYSSAL_BUILD_CAMERA_PREVIEW "Build USB preview using the camera driver" OFF)
if(ABYSSAL_BUILD_CAMERA_PREVIEW)
    if(NOT ABYSSAL_USE_PICO_SDK)
        message(FATAL_ERROR "Camera_Preview requires ABYSSAL_USE_PICO_SDK=ON")
    endif()
    include(camera_preview/target.cmake)
endif()
