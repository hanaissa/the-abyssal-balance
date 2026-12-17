#include <stddef.h>
#include <stdio.h>
#include "WaterLevel.h"
#include "AppConfig.h"
#include "hardware/gpio.h"

static unsigned checks, failures;
static uint16_t sample;
static unsigned adc_reads;

void adc_init(void) {}
void adc_gpio_init(unsigned pin) { (void)pin; }
void adc_select_input(unsigned input) { (void)input; }
uint16_t adc_read(void) { ++adc_reads; return sample; }
void gpio_init(unsigned pin) { (void)pin; }
void gpio_set_dir(unsigned pin, bool out) { (void)pin; (void)out; }
void gpio_put(unsigned pin, bool value) { (void)pin; (void)value; }
void gpio_set_drive_strength(unsigned pin, enum gpio_drive_strength drive) { (void)pin; (void)drive; }
void sleep_ms(uint32_t ms) { (void)ms; }
uint32_t time_us_32(void) { return 0; }

static void check(bool condition, const char *description) {
    ++checks;
    if (!condition) {
        ++failures;
        printf("FAIL: %s\n", description);
    }
}

/* Every ADC code: bounded, rising, no jumps, and reading = conversion. */
static void test_profile(const uint16_t points[4]) {
    uint16_t level = 999, previous = 0, measured = 0;
    const uint16_t levels[] = {0, 500, 750, 1000};
    check(water_level_set_calibration(points) == APP_OK, "valid calibration accepted");
    for (unsigned i = 0; i < 4; ++i) {
        check(water_level_from_raw(points[i], &level) == APP_OK && level == levels[i],
              "each calibration mark maps to its level");
    }
    for (unsigned raw = 0; raw <= 4095; ++raw) {
        adc_reads = 0;
        check(water_level_from_raw((uint16_t)raw, &level) == APP_OK &&
              level >= previous && level <= 1000, "all ADC codes are bounded and monotonic");
        check(adc_reads == 0, "conversion performs no ADC reads");
        if (raw > points[0] && raw <= points[3]) {
            unsigned segment = raw <= points[1] ? 1u : raw <= points[2] ? 2u : 3u;
            unsigned span = points[segment] - points[segment - 1];
            unsigned rise = levels[segment] - levels[segment - 1];
            check(level - previous <= (rise + span - 1) / span,
                  "straight lines: each ADC count moves the level by at most the slope");
        }
        sample = (uint16_t)raw;
        check(water_level_read(&measured) == APP_OK && measured == level &&
              adc_reads == WATER_SENSOR_SAMPLES, "a 9-sample reading matches the conversion");
        previous = level;
    }
}

/* Submit passes exactly for raw values whose level is within tolerance. */
static void test_tolerance(void) {
    const uint16_t targets[] = {500, 750, 1000};
    check(WATER_LEVEL_TOLERANCE == 25u, "submission tolerance is 25 calibrated units");
    for (unsigned t = 0; t < 3; ++t) {
        for (unsigned raw = 0; raw <= 4095; ++raw) {
            uint16_t level = 0;
            (void)water_level_from_raw((uint16_t)raw, &level);
            int difference = (int)level - (int)targets[t];
            bool inside = difference >= -25 && difference <= 25;
            check(water_level_within_tolerance(level, targets[t], WATER_LEVEL_TOLERANCE) == inside,
                  "tolerance is inclusive on both sides");
        }
    }
}

int main(void) {
    uint16_t level = 999;
    water_level_clear_calibration();
    check(water_level_from_raw(1850, NULL) == APP_ERROR, "NULL output rejected");
    check(water_level_from_raw(1850, &level) == APP_NOT_READY && level == 0,
          "missing calibration clears output and reports not ready");
    level = 999;
    check(water_level_from_raw(4096, &level) == APP_ERROR && level == 0,
          "invalid raw code is rejected even without calibration");
    check(water_level_init() == APP_OK, "init loads the configured table");
    const uint16_t table[4] = WATER_CALIBRATION_RAW;
    test_profile(table);
    test_tolerance();
    const uint16_t custom[4] = {10, 1010, 2010, 3010};
    test_profile(custom);
    check(water_level_from_raw(510, &level) == APP_OK && level == 250, "dry-to-tip interpolation");
    check(water_level_from_raw(1510, &level) == APP_OK && level == 625, "tip-to-half interpolation");
    check(water_level_from_raw(2510, &level) == APP_OK && level == 875, "half-to-full interpolation");
    check(water_level_from_raw(5, &level) == APP_OK && level == 0, "below dry clamps to 0");
    check(water_level_from_raw(4000, &level) == APP_OK && level == 1000, "above full clamps to 1000");
    check(water_level_set_calibration(NULL) == APP_ERROR, "invalid profile disables calibration");
    check(water_level_from_raw(1850, &level) == APP_NOT_READY && level == 0,
          "rejected calibration cannot be used");
    check(water_level_set_calibration(table) == APP_OK, "calibration can recover");
    water_level_clear_calibration();
    check(water_level_from_raw(2000, &level) == APP_NOT_READY && level == 0,
          "clearing calibration invalidates conversions");
    printf("Water conversion: %u checks, %u failures (all 4096 ADC codes, tolerance boundaries).\n",
           checks, failures);
    return failures == 0 ? 0 : 1;
}
