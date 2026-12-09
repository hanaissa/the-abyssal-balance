add_executable(Camera_Preview "${CMAKE_CURRENT_LIST_DIR}/main.c"
    # NOT IN CURRICULUM: Stage 4A approved existing USB/CRC sender compiled with this target's existing USB stdio configuration.
    "${CMAKE_CURRENT_LIST_DIR}/../drivers/camera/CameraTransport.c"
    # Existing safety drivers are used only to initialize/hold pumps and UV OFF.
    "${CMAKE_CURRENT_LIST_DIR}/../drivers/buttons/Buttons.c"
    "${CMAKE_CURRENT_LIST_DIR}/../drivers/motor/Pump.c"
    "${CMAKE_CURRENT_LIST_DIR}/../drivers/motor/L298N.c"
    "${CMAKE_CURRENT_LIST_DIR}/../drivers/uv/UV_LED.c"
    "${CMAKE_CURRENT_LIST_DIR}/response.c" "${CMAKE_CURRENT_LIST_DIR}/../drivers/display/LCD1602.c")
target_include_directories(Camera_Preview PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../drivers/display"
    "${CMAKE_CURRENT_LIST_DIR}/../drivers/buttons"
    "${CMAKE_CURRENT_LIST_DIR}/../drivers/motor"
    "${CMAKE_CURRENT_LIST_DIR}/../drivers/uv")
target_compile_definitions(Camera_Preview PRIVATE ABYSSAL_USE_PICO_SDK=1 LCD_USE_CAMERA_BUS=1)
target_link_libraries(Camera_Preview PRIVATE abyssal_camera)
pico_enable_stdio_usb(Camera_Preview 1)
pico_enable_stdio_uart(Camera_Preview 0)
pico_add_extra_outputs(Camera_Preview)
