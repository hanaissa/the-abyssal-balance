function(add_placeholder_test name)
    add_executable(${name} ${name}/main.c)
    target_link_libraries(${name} PRIVATE abyssal_core)
    target_include_directories(${name} PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src)
    if(NOT ABYSSAL_USE_PICO_SDK)
        add_test(NAME ${name} COMMAND ${name})
    endif()
endfunction()
if(ABYSSAL_USE_PICO_SDK)
    add_executable(RFID_Test RFID_Test/main.c)
    target_include_directories(RFID_Test PRIVATE ${CMAKE_SOURCE_DIR}/drivers/rfid)
    target_link_libraries(RFID_Test PRIVATE abyssal_core)
    pico_enable_stdio_usb(RFID_Test 1)
    pico_enable_stdio_uart(RFID_Test 0)
    pico_add_extra_outputs(RFID_Test)
endif()
if(ABYSSAL_USE_PICO_SDK)
    add_executable(ADCDrift_Test ADCDrift_Test/main.c)
    target_link_libraries(ADCDrift_Test PRIVATE pico_stdlib hardware_adc)
    target_include_directories(ADCDrift_Test PRIVATE ${CMAKE_SOURCE_DIR}/include)
    pico_enable_stdio_usb(ADCDrift_Test 1)
    pico_enable_stdio_uart(ADCDrift_Test 0)
    pico_add_extra_outputs(ADCDrift_Test)

    add_executable(WaterRawCsv_Test WaterLevel_Test/raw_csv_test.c)
    target_include_directories(WaterRawCsv_Test PRIVATE ${CMAKE_SOURCE_DIR}/include)
    target_link_libraries(WaterRawCsv_Test PRIVATE pico_stdlib hardware_adc)
    pico_enable_stdio_usb(WaterRawCsv_Test 1)
    pico_enable_stdio_uart(WaterRawCsv_Test 0)
    pico_add_extra_outputs(WaterRawCsv_Test)

    add_executable(WaterLevelRaw_Test WaterLevel_Test/raw_test.c
        ${CMAKE_SOURCE_DIR}/drivers/water/WaterLevel.c)
    target_include_directories(WaterLevelRaw_Test PRIVATE
        ${CMAKE_SOURCE_DIR}/drivers/water ${CMAKE_SOURCE_DIR}/include)
    target_compile_definitions(WaterLevelRaw_Test PRIVATE ABYSSAL_WATER_ADC_PIN=28)
    target_link_libraries(WaterLevelRaw_Test PRIVATE pico_stdlib hardware_adc)
    pico_enable_stdio_usb(WaterLevelRaw_Test 1)
    pico_enable_stdio_uart(WaterLevelRaw_Test 0)
    pico_add_extra_outputs(WaterLevelRaw_Test)

    add_executable(WaterLevelPower_Test WaterLevel_Test/power_test.c
        ${CMAKE_SOURCE_DIR}/drivers/water/WaterLevel.c)
    target_include_directories(WaterLevelPower_Test PRIVATE
        ${CMAKE_SOURCE_DIR}/drivers/water ${CMAKE_SOURCE_DIR}/include)
    target_link_libraries(WaterLevelPower_Test PRIVATE pico_stdlib hardware_adc)
    target_compile_definitions(WaterLevelPower_Test PRIVATE ABYSSAL_WATER_ADC_PIN=28)
    pico_enable_stdio_usb(WaterLevelPower_Test 1)
    pico_enable_stdio_uart(WaterLevelPower_Test 0)
    pico_add_extra_outputs(WaterLevelPower_Test)

    add_executable(WaterLevel_Test WaterLevel_Test/lcd_demo.c)
    target_link_libraries(WaterLevel_Test PRIVATE abyssal_core)
    pico_enable_stdio_usb(WaterLevel_Test 1)
    pico_enable_stdio_uart(WaterLevel_Test 0)
    pico_add_extra_outputs(WaterLevel_Test)
    target_include_directories(WaterLevel_Test PRIVATE ${CMAKE_SOURCE_DIR}/drivers/water)

    add_executable(WaterLevelDriftLCD_Test WaterLevel_Test/drift_lcd_test.c)
    target_link_libraries(WaterLevelDriftLCD_Test PRIVATE abyssal_core)
    pico_enable_stdio_usb(WaterLevelDriftLCD_Test 1)
    pico_enable_stdio_uart(WaterLevelDriftLCD_Test 0)
    pico_add_extra_outputs(WaterLevelDriftLCD_Test)

    # USB serial calibration: records the raw value at each tank mark and
    # prints the WATER_CALIBRATION_RAW line for include/AppConfig.h.
    add_executable(WaterCalibrate WaterLevel_Test/calibrate.c)
    target_link_libraries(WaterCalibrate PRIVATE abyssal_core)
    pico_enable_stdio_usb(WaterCalibrate 1)
    pico_enable_stdio_uart(WaterCalibrate 0)
    pico_add_extra_outputs(WaterCalibrate)

    add_executable(water_rfid_test WaterLevel_Test/water_rfid_test.c)
    target_link_libraries(water_rfid_test PRIVATE abyssal_core)
    pico_enable_stdio_usb(water_rfid_test 1)
    pico_enable_stdio_uart(water_rfid_test 0)
    pico_add_extra_outputs(water_rfid_test)

endif()
if(NOT ABYSSAL_USE_PICO_SDK)
    add_executable(WaterLevelDriver_Test WaterLevel_Test/test_driver.c
        ${CMAKE_SOURCE_DIR}/drivers/water/WaterLevel.c)
    target_compile_definitions(WaterLevelDriver_Test PRIVATE PICO_ON_DEVICE=1
        "WATER_CALIBRATION_RAW={30,1913,2062,2322}")
    target_include_directories(WaterLevelDriver_Test PRIVATE WaterLevel_Test/mock_sdk
        ${CMAKE_SOURCE_DIR}/drivers/water ${CMAKE_SOURCE_DIR}/include)
    add_test(NAME WaterLevelDriver_Test COMMAND WaterLevelDriver_Test)

    # Run these host-only executables directly; no new test framework is used.
    add_executable(StateMachine_Test Integration_Test/main.c Integration_Test/mock_drivers.c
        ${CMAKE_SOURCE_DIR}/drivers/camera/CameraTransport.c
        ${CMAKE_SOURCE_DIR}/camera_preview/response.c
        ${CMAKE_SOURCE_DIR}/src/StateMachine.c
        ${CMAKE_SOURCE_DIR}/drivers/water/WaterLevel.c
        ${CMAKE_SOURCE_DIR}/drivers/potentiometer/Potentiometer.c
        ${CMAKE_SOURCE_DIR}/drivers/buttons/Buttons.c
        ${CMAKE_SOURCE_DIR}/drivers/uv/UV_LED.c)
    target_compile_definitions(StateMachine_Test PRIVATE PICO_ON_DEVICE=1
        WATER_SENSOR_READ_INTERVAL_MS=0
        "WATER_CALIBRATION_RAW={30,1913,2062,2322}")
    target_include_directories(StateMachine_Test PRIVATE
        Integration_Test/mock_sdk WaterLevel_Test/mock_sdk
        ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/drivers/camera ${CMAKE_SOURCE_DIR}/camera_preview
        ${CMAKE_SOURCE_DIR}/drivers/water ${CMAKE_SOURCE_DIR}/drivers/rfid
        ${CMAKE_SOURCE_DIR}/drivers/potentiometer ${CMAKE_SOURCE_DIR}/drivers/buttons
        ${CMAKE_SOURCE_DIR}/drivers/display ${CMAKE_SOURCE_DIR}/drivers/motor
        ${CMAKE_SOURCE_DIR}/drivers/uv)
    add_executable(Stage2Integration_Test Integration_Test/test_coordinator.c Integration_Test/mock_drivers.c
        ${CMAKE_SOURCE_DIR}/src/main.c
        ${CMAKE_SOURCE_DIR}/drivers/camera/CameraTransport.c
        ${CMAKE_SOURCE_DIR}/camera_preview/response.c
        ${CMAKE_SOURCE_DIR}/src/StateMachine.c
        ${CMAKE_SOURCE_DIR}/drivers/water/WaterLevel.c
        ${CMAKE_SOURCE_DIR}/drivers/potentiometer/Potentiometer.c
        ${CMAKE_SOURCE_DIR}/drivers/buttons/Buttons.c
        ${CMAKE_SOURCE_DIR}/drivers/uv/UV_LED.c)
    target_compile_definitions(Stage2Integration_Test PRIVATE PICO_ON_DEVICE=1
        WATER_SENSOR_READ_INTERVAL_MS=0
        "WATER_CALIBRATION_RAW={30,1913,2062,2322}" ABYSSAL_COORDINATOR_TEST=1)
    target_include_directories(Stage2Integration_Test PRIVATE
        Integration_Test/mock_sdk WaterLevel_Test/mock_sdk
        ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/drivers/camera ${CMAKE_SOURCE_DIR}/camera_preview
        ${CMAKE_SOURCE_DIR}/drivers/water ${CMAKE_SOURCE_DIR}/drivers/rfid
        ${CMAKE_SOURCE_DIR}/drivers/potentiometer ${CMAKE_SOURCE_DIR}/drivers/buttons
        ${CMAKE_SOURCE_DIR}/drivers/display ${CMAKE_SOURCE_DIR}/drivers/motor
        ${CMAKE_SOURCE_DIR}/drivers/uv)
    add_executable(WaterLevelConversion_Test WaterLevel_Test/test_conversion.c
        ${CMAKE_SOURCE_DIR}/drivers/water/WaterLevel.c)
    target_compile_definitions(WaterLevelConversion_Test PRIVATE PICO_ON_DEVICE=1
        WATER_SENSOR_READ_INTERVAL_MS=0)
    target_include_directories(WaterLevelConversion_Test PRIVATE
        WaterLevel_Test/mock_sdk ${CMAKE_SOURCE_DIR}/include
        ${CMAKE_SOURCE_DIR}/drivers/water)
    add_executable(RFIDTargetRecord_Test RFID_Test/test_target_record.c
        ${CMAKE_SOURCE_DIR}/drivers/rfid/RC522.c)
    target_include_directories(RFIDTargetRecord_Test PRIVATE
        ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/drivers/rfid)
endif()
add_placeholder_test(Potentiometer_Test)
if(ABYSSAL_USE_PICO_SDK)
    pico_enable_stdio_usb(Potentiometer_Test 1)
    pico_enable_stdio_uart(Potentiometer_Test 0)
    pico_add_extra_outputs(Potentiometer_Test)
endif()
if(ABYSSAL_USE_PICO_SDK)
    add_executable(Pump_Test Pump_Test/bench.c)
    target_link_libraries(Pump_Test PRIVATE abyssal_core hardware_clocks)
    pico_enable_stdio_usb(Pump_Test 1)
    pico_enable_stdio_uart(Pump_Test 0)
    pico_add_extra_outputs(Pump_Test)
else()
    add_placeholder_test(Pump_Test)
endif()
if(ABYSSAL_USE_PICO_SDK)
    add_executable(LCDButtons_Test LCDButtons_Test/main.c)
    target_link_libraries(LCDButtons_Test PRIVATE abyssal_core)
    pico_enable_stdio_usb(LCDButtons_Test 1)
    pico_enable_stdio_uart(LCDButtons_Test 0)
    pico_add_extra_outputs(LCDButtons_Test)
else()
    add_placeholder_test(LCDButtons_Test)
endif()
target_include_directories(LCDButtons_Test PRIVATE
    ${CMAKE_SOURCE_DIR}/drivers/display ${CMAKE_SOURCE_DIR}/drivers/buttons)
if(NOT ABYSSAL_USE_PICO_SDK)
    add_executable(ButtonsDebounce_Test LCDButtons_Test/test_debounce.c
        ${CMAKE_SOURCE_DIR}/drivers/buttons/Buttons.c)
    target_compile_definitions(ButtonsDebounce_Test PRIVATE PICO_ON_DEVICE=1)
    target_include_directories(ButtonsDebounce_Test PRIVATE LCDButtons_Test/mock_sdk
        ${CMAKE_SOURCE_DIR}/drivers/buttons ${CMAKE_SOURCE_DIR}/include)
    add_test(NAME ButtonsDebounce_Test COMMAND ButtonsDebounce_Test)
endif()
if(ABYSSAL_USE_PICO_SDK)
    add_executable(CameraOCR_Test ${CMAKE_SOURCE_DIR}/src/main.c)
    target_link_libraries(CameraOCR_Test PRIVATE abyssal_core)
    pico_enable_stdio_usb(CameraOCR_Test 1)
    pico_enable_stdio_uart(CameraOCR_Test 0)
    pico_add_extra_outputs(CameraOCR_Test)
endif()
if(ABYSSAL_USE_PICO_SDK)
    add_executable(UV_LED_Test UV_LED_Test/main.c)
    target_include_directories(UV_LED_Test PRIVATE ${CMAKE_SOURCE_DIR}/drivers/uv)
    target_link_libraries(UV_LED_Test PRIVATE abyssal_core)
    pico_enable_stdio_usb(UV_LED_Test 1)
    pico_enable_stdio_uart(UV_LED_Test 0)
    pico_add_extra_outputs(UV_LED_Test)
endif()

if(NOT ABYSSAL_USE_PICO_SDK)
    add_executable(L298NInterlock_Test DriverSafety_Test/test_interlock.c
        ${CMAKE_SOURCE_DIR}/drivers/motor/Pump.c ${CMAKE_SOURCE_DIR}/drivers/motor/L298N.c)
    target_compile_definitions(L298NInterlock_Test PRIVATE PICO_ON_DEVICE=1)
    target_include_directories(L298NInterlock_Test PRIVATE DriverSafety_Test/mock_sdk
        ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/drivers/motor)
    add_test(NAME L298NInterlock_Test COMMAND L298NInterlock_Test)
endif()

if(NOT ABYSSAL_USE_PICO_SDK)
    add_executable(LCDSafetyService_Test DriverSafety_Test/test_lcd_service.c
        ${CMAKE_SOURCE_DIR}/drivers/display/LCD1602.c)
    target_compile_definitions(LCDSafetyService_Test PRIVATE ABYSSAL_USE_PICO_SDK=1)
    target_include_directories(LCDSafetyService_Test PRIVATE DriverSafety_Test/mock_sdk
        ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/drivers/display)
    add_test(NAME LCDSafetyService_Test COMMAND LCDSafetyService_Test)
endif()
