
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

#ifdef PICO_ON_DEVICE
#include "hardware/adc.h"
#include "pico/stdlib.h"
#endif

static uint16_t last_raw;
static bool last_raw_valid;
static bool initialized;
static WaterLevelCalibrationPoint calibration[4];
static bool calibrated;

/* Measured sensor ranges collected on 2026-12-11; restored on every init. */
static const WaterLevelCalibrationPoint default_calibration[4] = {
    {25, 30, 37},
    {1856, 1913, 1988},
    {2025, 2062, 2112},
    {2304, 2322, 2340}
};

void water_level_clear_calibration(void) {
    calibrated = false;
}

bool water_level_is_calibrated(void) {
    return calibrated;
}

AppStatus water_level_set_calibration(const WaterLevelCalibrationPoint points[4]) {
    water_level_clear_calibration();
    if (!points) { return APP_ERROR; }
    for (unsigned i = 0; i < 4; ++i) {
        if (points[i].minimum > points[i].center ||
            points[i].center > points[i].maximum || points[i].maximum > 4095u ||
            (i && points[i - 1].maximum >= points[i].minimum)) {
            return APP_ERROR;
        }
    }
    for (unsigned i = 0; i < 4; ++i) { calibration[i] = points[i]; }
    calibrated = true;
    return APP_OK;
}

/* Validated bands are separate; interpolate only in the gaps. */
static uint16_t scale_raw(uint16_t raw) {
    static const uint16_t level[] = {0, 500, 750, 1000};
    for (unsigned i = 0; i < 4; ++i) {
        if (raw <= calibration[i].maximum) {
            if (!i || raw >= calibration[i].minimum) { return level[i]; }
            uint32_t span = calibration[i].minimum - calibration[i - 1].maximum;
            uint32_t value = (uint32_t)(raw - calibration[i - 1].maximum) *
                             (level[i] - level[i - 1]);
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

AppStatus water_level_init(void)
{
    initialized = false;
    last_raw_valid = false;
    water_level_clear_calibration();
#ifdef PICO_ON_DEVICE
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
    adc_select_input(ABYSSAL_WATER_ADC_PIN - 26);
    *level = adc_read();
    if (*level > 4095u) { *level = 0; return APP_ERROR; }

    return APP_OK;
#else
    return APP_UNSUPPORTED;
#endif
}

static AppStatus read_filtered_raw(uint16_t *raw,
    bool (*service)(void *context), void *context) {
    last_raw_valid = false;
    *raw = 0;
    uint16_t samples[5];
    for (unsigned i = 0; i < 5; ++i) {
        if (service != NULL && !service(context)) { return APP_NOT_READY; }
        AppStatus status = water_level_read_raw(&samples[i]);
        if (status != APP_OK) { return status; }
        unsigned j = i;
        while (j > 0 && samples[j] < samples[j - 1]) {
            uint16_t previous = samples[j - 1];
            samples[j - 1] = samples[j];
            samples[j] = previous;
            --j;
        }
#ifdef PICO_ON_DEVICE
        if (i + 1 < 5) {
            if (service == NULL) {
                sleep_ms(10);
            } else {
                for (unsigned delay = 0; delay < 10; ++delay) {
                    if (!service(context)) { return APP_NOT_READY; }
                    sleep_ms(1);
                }
            }
        }
#endif
    }
    last_raw = samples[2];
    last_raw_valid = true;
    *raw = last_raw;
    return APP_OK;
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

AppStatus water_level_capture_calibration_point(WaterLevelCalibrationPoint *point) {
    if (!point) { return APP_ERROR; }
    *point = (WaterLevelCalibrationPoint){0};
    uint16_t values[16];
    for (unsigned i = 0; i < 16; ++i) {
        AppStatus status = read_filtered_raw(&values[i], NULL, NULL);
        if (status != APP_OK) { return status; }
        unsigned j = i;
        while (j && values[j] < values[j - 1]) {
            uint16_t previous = values[j - 1];
            values[j - 1] = values[j];
            values[j] = previous;
            --j;
        }
#ifdef PICO_ON_DEVICE
        if (i + 1 < 16) { sleep_ms(60); }
#endif
    }
    point->minimum = values[0];
    point->center = (uint16_t)(((uint32_t)values[7] + values[8]) / 2);
    point->maximum = values[15];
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
