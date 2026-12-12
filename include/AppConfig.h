#ifndef ABYSSAL_APP_CONFIG_H
#define ABYSSAL_APP_CONFIG_H
#define PIN_RFID_MISO 16
#define PIN_RFID_NSS 17
#define PIN_RFID_SCK 18
#define PIN_RFID_MOSI 19
#define PIN_RFID_RST 20
#define PIN_POTENTIOMETER 26
#define PIN_WATER_LEVEL 28
#define PIN_LCD_SDA 10
#define PIN_LCD_SCL 11
#define PIN_SUBMIT_BUTTON 14
#define PIN_RESET_BUTTON 15
/* Two fixed-direction pumps: direction inputs are hardwired, not GPIOs. */
#define PIN_PUMP_FILL_ENABLE 8
#define PIN_PUMP_DRAIN_ENABLE 9
#define PIN_UV_LED 22
/* Camera is a laptop USB webcam; production reserves no camera GPIOs. */
#define WATER_LEVEL_TOLERANCE 30u
#define POTENTIOMETER_DEAD_ZONE_PERCENT 5u
#endif
