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

/* ---- Water sensor ------------------------------------------------------ */
/* 1: the sensor's + pin is wired to PIN_WATER_POWER and is powered only while
 *    a reading is taken. This slows the corrosion that makes readings drift.
 * 0: the sensor's + pin is wired to 3V3 and is always powered; GP2 unused.
 * GP2 was the old Pico camera D2 pin; the camera now runs on the laptop. */
#define WATER_SENSOR_SWITCHED_POWER 1
#define PIN_WATER_POWER 2
/* Wait after switching the sensor on, before sampling. */
#define WATER_SENSOR_SETTLE_MS 5u
/* Each reading: 9 ADC samples, sorted; the middle 5 are averaged. */
#define WATER_SENSOR_SAMPLES 9u
#define WATER_SENSOR_KEEP_SAMPLES 5u
/* At most one new reading per interval; calls in between reuse the last one.
 * Host unit tests may override this with a compile definition. */
#ifndef WATER_SENSOR_READ_INTERVAL_MS
#define WATER_SENSOR_READ_INTERVAL_MS 250u
#endif

/* Raw ADC values for the tank marks, in this order:
 *   dry (level 0), tip just wet (500), sensor 50% wet (750), fully wet (1000).
 * Levels between marks are a straight line; below dry is 0, above full 1000.
 * Measured 2026-12-13 with the sensor + on GP2 (switched power), sensor
 * raised so the full mark stays below the point where the reading jumped.
 * WaterCalibrate waited for each reading to settle (12-55 s after wetting).
 * To redo it, flash WaterCalibrate and paste its output line here.
 * Host tests use their own fixed table, so this line can change freely. */
#ifndef WATER_CALIBRATION_RAW
#define WATER_CALIBRATION_RAW { 490, 1277, 1671, 1950 }
#endif

/* Submit passes when |current level - target level| <= this (0..1000 scale). */
#define WATER_LEVEL_TOLERANCE 25u
#define POTENTIOMETER_DEAD_ZONE_PERCENT 5u
#endif
