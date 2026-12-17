#include "WaterLevel.h"
#include "AppConfig.h"
#include <stddef.h>
#include "OsPort.h"

#ifndef ABYSSAL_WATER_ADC_PIN
#define ABYSSAL_WATER_ADC_PIN PIN_WATER_LEVEL
#endif
#if ABYSSAL_WATER_ADC_PIN < 26 || ABYSSAL_WATER_ADC_PIN > 29
#error "Water sensor must use an external ADC GPIO (26..29)"
#endif
#if WATER_SENSOR_KEEP_SAMPLES == 0 || WATER_SENSOR_KEEP_SAMPLES > WATER_SENSOR_SAMPLES || \
    (WATER_SENSOR_SAMPLES - WATER_SENSOR_KEEP_SAMPLES) % 2 != 0
#error "Water samples: keep 1..all, dropping the same number at each end"
#endif

#if WATER_SENSOR_SWITCHED_POWER && \
    (PIN_WATER_POWER == PIN_RFID_MISO || PIN_WATER_POWER == PIN_RFID_NSS || \
     PIN_WATER_POWER == PIN_RFID_SCK || PIN_WATER_POWER == PIN_RFID_MOSI || \
     PIN_WATER_POWER == PIN_RFID_RST || PIN_WATER_POWER == PIN_POTENTIOMETER || \
     PIN_WATER_POWER == PIN_WATER_LEVEL || PIN_WATER_POWER == PIN_LCD_SDA || \
     PIN_WATER_POWER == PIN_LCD_SCL || PIN_WATER_POWER == PIN_SUBMIT_BUTTON || \
     PIN_WATER_POWER == PIN_RESET_BUTTON || PIN_WATER_POWER == PIN_PUMP_FILL_ENABLE || \
     PIN_WATER_POWER == PIN_PUMP_DRAIN_ENABLE || PIN_WATER_POWER == PIN_UV_LED)
#error "PIN_WATER_POWER is already used by another part; pick a free GPIO"
#endif

#ifdef PICO_ON_DEVICE
#include "hardware/adc.h"
#include "hardware/gpio.h"
#include "pico/stdlib.h"
#endif

static uint16_t last_raw;
static bool last_raw_valid;
static bool initialized;
static uint16_t calibration[WATER_LEVEL_CALIBRATION_POINTS];
static bool calibrated;

static const uint16_t default_calibration[WATER_LEVEL_CALIBRATION_POINTS] =
    WATER_CALIBRATION_RAW;

void water_level_clear_calibration(void) {
    calibrated = false;
}

bool water_level_is_calibrated(void) {
    return calibrated;
}

AppStatus water_level_set_calibration(const uint16_t raw[WATER_LEVEL_CALIBRATION_POINTS]) {
    water_level_clear_calibration();
    if (!raw) { return APP_ERROR; }
    for (unsigned i = 0; i < WATER_LEVEL_CALIBRATION_POINTS; ++i) {
        if (raw[i] > 4095u || (i && raw[i - 1] >= raw[i])) { return APP_ERROR; }
    }
    for (unsigned i = 0; i < WATER_LEVEL_CALIBRATION_POINTS; ++i) { calibration[i] = raw[i]; }
    calibrated = true;
    return APP_OK;
}

static uint16_t scale_raw(uint16_t raw) {
    static const uint16_t level[WATER_LEVEL_CALIBRATION_POINTS] = {0, 400, 500, 600, 750, 800, 900, 1000};
    if (raw <= calibration[0]) { return 0; }
    for (unsigned i = 1; i < WATER_LEVEL_CALIBRATION_POINTS; ++i) {
        if (raw <= calibration[i]) {
            uint32_t span = calibration[i] - calibration[i - 1];
            uint32_t value = (uint32_t)(raw - calibration[i - 1]) * (level[i] - level[i - 1]);
            return (uint16_t)(level[i - 1] + (value + span / 2) / span);
        }
    }
    return 1000;
}

AppStatus water_level_from_raw(uint16_t raw, uint16_t *level) {
    if (level == NULL) { return APP_ERROR; }
    *level = 0;
    if (raw > 4095u) { return APP_ERROR; }
    if (!calibrated) { return APP_NOT_READY; }
    *level = scale_raw(raw);
    return APP_OK;
}

#ifdef PICO_ON_DEVICE
static void sensor_power(bool on) {
#if WATER_SENSOR_SWITCHED_POWER
    gpio_put(PIN_WATER_POWER, on);
#else
    (void)on;
#endif
}

static void sensor_power_on(void) {
    sensor_power(true);
#if WATER_SENSOR_SWITCHED_POWER
    os_delay_ms(WATER_SENSOR_SETTLE_MS);
#endif
}
#endif

AppStatus water_level_init(void)
{
    initialized = false;
    last_raw_valid = false;
    water_level_clear_calibration();
#ifdef PICO_ON_DEVICE
#if WATER_SENSOR_SWITCHED_POWER
    gpio_init(PIN_WATER_POWER);
    gpio_put(PIN_WATER_POWER, false);
    gpio_set_dir(PIN_WATER_POWER, GPIO_OUT);
    gpio_set_drive_strength(PIN_WATER_POWER, GPIO_DRIVE_STRENGTH_12MA);
#endif
    adc_init();
    adc_gpio_init(ABYSSAL_WATER_ADC_PIN);
    initialized = true;

    return water_level_set_calibration(default_calibration);
#else
    return APP_UNSUPPORTED;
#endif
}

/* One unfiltered sample (0..4095). Used by the driver tests. */
AppStatus water_level_read_raw(uint16_t *raw)
{
    if (raw == NULL)
    {
        return APP_ERROR;
    }
    *raw = 0;

#ifdef PICO_ON_DEVICE
    if (!initialized) { return APP_NOT_READY; }
    sensor_power_on();
    adc_select_input(ABYSSAL_WATER_ADC_PIN - 26);
    *raw = adc_read();
    sensor_power(false);

    return APP_OK;
#else
    return APP_UNSUPPORTED;
#endif
}

static AppStatus sample_sensor(uint16_t *raw) {
    last_raw_valid = false;
    *raw = 0;
#ifdef PICO_ON_DEVICE
    if (!initialized) { return APP_NOT_READY; }
    sensor_power_on();
    uint16_t samples[WATER_SENSOR_SAMPLES];
    adc_select_input(ABYSSAL_WATER_ADC_PIN - 26);
    for (unsigned i = 0; i < WATER_SENSOR_SAMPLES; ++i) { samples[i] = adc_read(); }
    sensor_power(false);
    /* Insertion sort, then average the middle samples (drops spikes). */
    for (unsigned i = 1; i < WATER_SENSOR_SAMPLES; ++i) {
        unsigned j = i;
        while (j > 0 && samples[j] < samples[j - 1]) {
            uint16_t previous = samples[j - 1];
            samples[j - 1] = samples[j];
            samples[j] = previous;
            --j;
        }
    }
    uint32_t sum = 0;
    const unsigned first = (WATER_SENSOR_SAMPLES - WATER_SENSOR_KEEP_SAMPLES) / 2u;
    for (unsigned i = first; i < first + WATER_SENSOR_KEEP_SAMPLES; ++i) { sum += samples[i]; }
    last_raw = (uint16_t)((sum + WATER_SENSOR_KEEP_SAMPLES / 2u) / WATER_SENSOR_KEEP_SAMPLES);
    last_raw_valid = true;
    *raw = last_raw;
    return APP_OK;
#else
    return APP_UNSUPPORTED;
#endif
}

AppStatus water_level_read_fresh(uint16_t *level) {
    if (!level) { return APP_ERROR; }
    *level = 0;
    uint16_t raw;
    AppStatus status = sample_sensor(&raw);
    if (status != APP_OK) { return status; }
    return water_level_from_raw(raw, level);
}

AppStatus water_level_capture_calibration_point(uint16_t *raw) {
    enum { READINGS = 8 };
    if (!raw) { return APP_ERROR; }
    *raw = 0;
    uint32_t sum = 0;
    for (unsigned i = 0; i < READINGS; ++i) {
        uint16_t value;
        AppStatus status = sample_sensor(&value);
        if (status != APP_OK) { return status; }
        sum += value;
#ifdef PICO_ON_DEVICE
        if (i + 1 < READINGS) { os_delay_ms(WATER_SENSOR_READ_INTERVAL_MS); }
#endif
    }
    *raw = (uint16_t)((sum + READINGS / 2) / READINGS);
    return APP_OK;
}

AppStatus water_level_get_last_raw(uint16_t *raw) {
    if (!raw) { return APP_ERROR; }
    *raw = 0;
    if (!last_raw_valid) { return APP_NOT_READY; }
    *raw = last_raw;
    return APP_OK;
}

bool water_level_within_tolerance(
    uint16_t level,
    uint16_t target,
    uint16_t tolerance)
{
    int difference = (int)level - (int)target;

    return difference >= -(int)tolerance &&
           difference <= (int)tolerance;
}
