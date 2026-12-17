#include "WaterLevel.h"
#include "AppConfig.h"
#include <stddef.h>

/* A sensor-only diagnostic can select another ADC GPIO without changing
 * the production pin map. RP2040 external ADC GPIOs are 26 through 29. */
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
static uint32_t last_read_at_us;
#ifdef ABYSSAL_WATER_USB_TRACE
#if ABYSSAL_WATER_ADC_PIN != 28
#error "Water USB trace requires GP28/ADC2; check the configured water input."
#endif
static uint16_t last_first_sample;
#endif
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

/* Straight line between neighbouring marks: no flat bands, no jumps. */
static uint16_t scale_raw(uint16_t raw) {
    static const uint16_t level[WATER_LEVEL_CALIBRATION_POINTS] = {0, 500, 750, 1000};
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

/* Power the sensor and wait for it to settle. False if service cancelled. */
static bool sensor_power_on(bool (*service)(void *context), void *context) {
    sensor_power(true);
#if WATER_SENSOR_SWITCHED_POWER
    if (service == NULL) {
        sleep_ms(WATER_SENSOR_SETTLE_MS);
    } else {
        for (unsigned ms = 0; ms < WATER_SENSOR_SETTLE_MS; ++ms) {
            if (!service(context)) { sensor_power(false); return false; }
            sleep_ms(1);
        }
    }
#endif
    if (service != NULL && !service(context)) { sensor_power(false); return false; }
    return true;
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
    /* Keep the supply close to 3.3 V while the sensor draws current. */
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

AppStatus water_level_read_raw(uint16_t *level)
{
    if (level == NULL)
    {
        return APP_ERROR;
    }
    *level = 0;

#ifdef PICO_ON_DEVICE
    if (!initialized) { return APP_NOT_READY; }
    (void)sensor_power_on(NULL, NULL);
    adc_select_input(ABYSSAL_WATER_ADC_PIN - 26);
    *level = adc_read();
    sensor_power(false);
    if (*level > 4095u) { *level = 0; return APP_ERROR; }

    return APP_OK;
#else
    return APP_UNSUPPORTED;
#endif
}

/* One physical reading: power on, settle, 9 samples, power off, then the
 * average of the middle 5 sorted samples. */
static AppStatus sample_sensor(uint16_t *raw,
    bool (*service)(void *context), void *context) {
    last_raw_valid = false;
    *raw = 0;
#ifdef PICO_ON_DEVICE
    if (!initialized) { return APP_NOT_READY; }
    if (!sensor_power_on(service, context)) { return APP_NOT_READY; }
    uint16_t samples[WATER_SENSOR_SAMPLES];
    adc_select_input(ABYSSAL_WATER_ADC_PIN - 26);
    for (unsigned i = 0; i < WATER_SENSOR_SAMPLES; ++i) { samples[i] = adc_read(); }
    sensor_power(false);
#ifdef ABYSSAL_WATER_USB_TRACE
    last_first_sample = samples[0];
#endif
    for (unsigned i = 0; i < WATER_SENSOR_SAMPLES; ++i) {
        if (samples[i] > 4095u) { return APP_ERROR; }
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
    last_read_at_us = time_us_32();
    last_raw_valid = true;
    *raw = last_raw;
    return APP_OK;
#else
    (void)service; (void)context;
    return APP_UNSUPPORTED;
#endif
}

/* Reuse the previous reading inside the minimum read interval. */
static AppStatus read_filtered_raw(uint16_t *raw,
    bool (*service)(void *context), void *context) {
#ifdef PICO_ON_DEVICE
    if (last_raw_valid && WATER_SENSOR_READ_INTERVAL_MS > 0u &&
        (uint32_t)(time_us_32() - last_read_at_us) < WATER_SENSOR_READ_INTERVAL_MS * 1000u) {
        if (service != NULL && !service(context)) {
            last_raw_valid = false;
            *raw = 0;
            return APP_NOT_READY;
        }
        *raw = last_raw;
        return APP_OK;
    }
#endif
    return sample_sensor(raw, service, context);
}

AppStatus water_level_read_serviced(uint16_t *level,
    bool (*service)(void *context), void *context) {
    if (!level) { last_raw_valid = false; return APP_ERROR; }
    *level = 0;
    uint16_t raw;
    AppStatus status = read_filtered_raw(&raw, service, context);
    if (status != APP_OK) { return status; }
    return water_level_from_raw(raw, level);
}

AppStatus water_level_read(uint16_t *level) {
    return water_level_read_serviced(level, NULL, NULL);
}

AppStatus water_level_capture_calibration_point(uint16_t *raw) {
    enum { READINGS = 8 };
    if (!raw) { return APP_ERROR; }
    *raw = 0;
    uint32_t sum = 0;
    for (unsigned i = 0; i < READINGS; ++i) {
        uint16_t value;
        AppStatus status = sample_sensor(&value, NULL, NULL);
        if (status != APP_OK) { return status; }
        sum += value;
#ifdef PICO_ON_DEVICE
        if (i + 1 < READINGS) { sleep_ms(WATER_SENSOR_READ_INTERVAL_MS); }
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

#ifdef ABYSSAL_WATER_USB_TRACE
AppStatus water_level_get_last_first_sample(uint16_t *raw) {
    if (!raw) { return APP_ERROR; }
    *raw = 0;
    if (!last_raw_valid) { return APP_NOT_READY; }
    *raw = last_first_sample;
    return APP_OK;
}
#endif

bool water_level_within_tolerance(
    uint16_t level,
    uint16_t target,
    uint16_t tolerance)
{
    int difference = (int)level - (int)target;

    return difference >= -(int)tolerance &&
           difference <= (int)tolerance;
}
