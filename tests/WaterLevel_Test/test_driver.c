#include <stdio.h>
#include "WaterLevel.h"
#include "AppConfig.h"
#include "hardware/gpio.h"
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x); return 1; } } while (0)

static uint16_t samples[9];
static unsigned sample_index, adc_reads, adc_inits, adc_pin, adc_input, wrong_channel_reads;
static unsigned unpowered_reads, power_pin_inits, power_pin_dir, power_pin_drive, sleep_total;
static bool powered;
static uint32_t now_us;

void adc_init(void) { ++adc_inits; }
void adc_gpio_init(unsigned pin) { adc_pin = pin; }
void adc_select_input(unsigned input) { adc_input = input; }
uint16_t adc_read(void) {
    if (adc_input != 2) { ++wrong_channel_reads; }
    if (!powered) { ++unpowered_reads; }
    ++adc_reads;
    return samples[sample_index++ % 9];
}
void gpio_init(unsigned pin) { if (pin == PIN_WATER_POWER) { ++power_pin_inits; } }
void gpio_set_dir(unsigned pin, bool out) { if (pin == PIN_WATER_POWER) { power_pin_dir = out; } }
void gpio_put(unsigned pin, bool value) { if (pin == PIN_WATER_POWER) { powered = value; } }
void gpio_set_drive_strength(unsigned pin, enum gpio_drive_strength drive) {
    if (pin == PIN_WATER_POWER) { power_pin_drive = drive; }
}
void sleep_ms(uint32_t ms) { sleep_total += ms; now_us += ms * 1000u; }
uint32_t time_us_32(void) { return now_us; }

static unsigned service_calls, cancel_after;
static bool service(void *context) {
    (void)context;
    adc_select_input(0); /* a potentiometer read may switch the ADC input */
    ++service_calls;
    return service_calls < cancel_after;
}
static void feed(uint16_t raw) {
    sample_index = adc_reads = sleep_total = 0;
    for (unsigned i = 0; i < 9; ++i) { samples[i] = raw; }
    now_us += 1000000u; /* past the minimum read interval */
}

int main(void) {
    uint16_t level = 999, raw = 999;
    CHECK(water_level_read(&level) == APP_NOT_READY && level == 0);
    CHECK(water_level_read(NULL) == APP_ERROR);
    CHECK(water_level_read_raw(NULL) == APP_ERROR);
    CHECK(water_level_get_last_raw(NULL) == APP_ERROR);
    CHECK(water_level_capture_calibration_point(NULL) == APP_ERROR);
    CHECK(water_level_from_raw(100, NULL) == APP_ERROR);

    /* Init: ADC on GP28, sensor power pin is an output, off, strong drive. */
    CHECK(water_level_init() == APP_OK && adc_inits == 1 && adc_pin == 28);
    CHECK(power_pin_inits == 1 && power_pin_dir == GPIO_OUT && !powered &&
          power_pin_drive == GPIO_DRIVE_STRENGTH_12MA);
    CHECK(water_level_is_calibrated());
    CHECK(water_level_get_last_raw(&raw) == APP_NOT_READY && raw == 0);

    /* Default table maps each mark exactly. */
    const uint16_t table[] = WATER_CALIBRATION_RAW;
    const uint16_t marks[] = {0, 500, 750, 1000};
    for (unsigned i = 0; i < 4; ++i) {
        CHECK(water_level_from_raw(table[i], &level) == APP_OK && level == marks[i]);
    }

    /* One reading: power on, 5 ms settle, 9 samples while powered, power off. */
    feed(1913);
    CHECK(water_level_read(&level) == APP_OK && level == 500);
    CHECK(adc_reads == 9 && unpowered_reads == 0 && !powered && sleep_total == 5);
    CHECK(water_level_get_last_raw(&raw) == APP_OK && raw == 1913 && adc_input == 2);

    /* Sorted, the middle five are averaged: outliers at both ends are ignored. */
    feed(0);
    const uint16_t spread[9] = {4095, 0, 1000, 1002, 1004, 1006, 1008, 10, 4000};
    for (unsigned i = 0; i < 9; ++i) { samples[i] = spread[i]; }
    CHECK(water_level_read(&level) == APP_OK);
    CHECK(water_level_get_last_raw(&raw) == APP_OK && raw == 1004);

    /* At most one physical reading per WATER_SENSOR_READ_INTERVAL_MS. */
    feed(2062);
    CHECK(water_level_read(&level) == APP_OK && level == 750 && adc_reads == 9);
    samples[0] = samples[1] = samples[2] = samples[3] = samples[4] = 2322;
    samples[5] = samples[6] = samples[7] = samples[8] = 2322;
    now_us += (WATER_SENSOR_READ_INTERVAL_MS - 1u) * 1000u;
    CHECK(water_level_read(&level) == APP_OK && level == 750 && adc_reads == 9);
    now_us += 1000u;
    CHECK(water_level_read(&level) == APP_OK && level == 1000 && adc_reads == 18);

    /* Calibration: strictly rising, at most 4095. Invalid input disables it. */
    const uint16_t custom[4] = {100, 1100, 2100, 3100};
    CHECK(water_level_set_calibration(custom) == APP_OK);
    const uint16_t inputs[] = {0, 100, 101, 600, 1100, 1600, 2100, 2600, 3100, 4095};
    const uint16_t expected[] = {0, 0, 1, 250, 500, 625, 750, 875, 1000, 1000};
    for (unsigned i = 0; i < sizeof inputs / sizeof inputs[0]; ++i) {
        CHECK(water_level_from_raw(inputs[i], &level) == APP_OK && level == expected[i]);
    }
    /* Straight lines: no flat bands, no jumps, never decreasing. */
    uint16_t previous = 0;
    for (unsigned adc = 0; adc <= 4095; ++adc) {
        CHECK(water_level_from_raw((uint16_t)adc, &level) == APP_OK && level <= 1000);
        CHECK(level >= previous && level - previous <= 1);
        previous = level;
    }
    CHECK(water_level_from_raw(4096, &level) == APP_ERROR && level == 0);
    const uint16_t flat[4] = {100, 1100, 1100, 3100};
    CHECK(water_level_set_calibration(flat) == APP_ERROR && !water_level_is_calibrated());
    CHECK(water_level_from_raw(1000, &level) == APP_NOT_READY && level == 0);
    const uint16_t falling[4] = {100, 1100, 900, 3100};
    CHECK(water_level_set_calibration(falling) == APP_ERROR);
    const uint16_t too_big[4] = {100, 1100, 2100, 4096};
    CHECK(water_level_set_calibration(too_big) == APP_ERROR);
    CHECK(water_level_set_calibration(NULL) == APP_ERROR);
    CHECK(water_level_set_calibration(custom) == APP_OK);

    /* Uncalibrated reads still record the raw value for diagnostics. */
    water_level_clear_calibration();
    feed(2050);
    CHECK(water_level_read(&level) == APP_NOT_READY && level == 0);
    CHECK(water_level_get_last_raw(&raw) == APP_OK && raw == 2050);
    CHECK(water_level_set_calibration(custom) == APP_OK);

    /* An impossible ADC value fails the read with the sensor powered off. */
    feed(1100); samples[4] = 4096;
    CHECK(water_level_read(&level) == APP_ERROR && level == 0 && !powered);
    CHECK(water_level_get_last_raw(&raw) == APP_NOT_READY && raw == 0);

    /* Service runs during the settle wait; cancelling powers the sensor off. */
    feed(1100);
    service_calls = 0; cancel_after = 2;
    CHECK(water_level_read_serviced(&level, service, NULL) == APP_NOT_READY && level == 0);
    CHECK(adc_reads == 0 && !powered);
    CHECK(water_level_get_last_raw(&raw) == APP_NOT_READY && raw == 0);
    feed(1100);
    service_calls = 0; cancel_after = 1000;
    CHECK(water_level_read_serviced(&level, service, NULL) == APP_OK && level == 500);
    CHECK(service_calls >= WATER_SENSOR_SETTLE_MS && wrong_channel_reads == 0 && !powered);
    /* A reused reading still services controls once, and can be cancelled. */
    service_calls = 0;
    CHECK(water_level_read_serviced(&level, service, NULL) == APP_OK && level == 500 &&
          service_calls == 1 && adc_reads == 9);
    service_calls = 0; cancel_after = 1;
    CHECK(water_level_read_serviced(&level, service, NULL) == APP_NOT_READY && level == 0);
    CHECK(water_level_get_last_raw(&raw) == APP_NOT_READY);

    /* Calibration capture: average of 8 fresh readings, spaced by the interval. */
    feed(0);
    const uint16_t series[9] = {100, 100, 100, 100, 100, 100, 100, 100, 100};
    for (unsigned i = 0; i < 9; ++i) { samples[i] = series[i]; }
    uint16_t point = 999;
    CHECK(water_level_capture_calibration_point(&point) == APP_OK && point == 100);
    CHECK(adc_reads == 8 * 9 && !powered &&
          sleep_total == 8 * WATER_SENSOR_SETTLE_MS + 7 * WATER_SENSOR_READ_INTERVAL_MS);
    feed(4096);
    CHECK(water_level_capture_calibration_point(&point) == APP_ERROR && point == 0);

    /* Single raw diagnostic sample is also taken with the sensor powered. */
    feed(2222);
    unpowered_reads = 0;
    CHECK(water_level_read_raw(&raw) == APP_OK && raw == 2222 && adc_reads == 1 &&
          unpowered_reads == 0 && !powered);

    /* Init restores the configured table. */
    CHECK(water_level_init() == APP_OK && water_level_is_calibrated());
    CHECK(water_level_from_raw(table[2], &level) == APP_OK && level == 750);
    puts("PASS water driver: switched power, 9-sample trimmed mean, read interval, linear calibration, faults.");
    return 0;
}
