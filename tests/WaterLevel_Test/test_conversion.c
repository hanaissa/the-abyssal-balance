#include <stddef.h>
#include <stdio.h>
#include "WaterLevel.h"

static unsigned checks, failures;
static uint16_t sample;
static unsigned adc_reads, delays;

void adc_init(void) {}
void adc_gpio_init(unsigned pin) { (void)pin; }
void adc_select_input(unsigned input) { (void)input; }
uint16_t adc_read(void) { ++adc_reads; return sample; }
void sleep_ms(uint32_t ms) { (void)ms; ++delays; }

static void check(bool condition, const char *description) {
    ++checks;
    if (!condition) {
        ++failures;
        printf("FAIL: %s\n", description);
    }
}

static void test_profile(const WaterLevelCalibrationPoint points[4]) {
    uint16_t level = 999, previous = 0, raw_diagnostic = 999, measured = 0;
    const uint16_t levels[] = {0, 500, 750, 1000};
    check(water_level_set_calibration(points) == APP_OK, "valid calibration accepted");
    sample = 1234;
    check(water_level_read(&measured) == APP_OK, "mock sensor reading available");
    adc_reads = delays = 0;
    for (unsigned i = 0; i < 4; ++i) {
        for (unsigned raw = points[i].minimum; raw <= points[i].maximum; ++raw) {
            check(water_level_from_raw((uint16_t)raw, &level) == APP_OK && level == levels[i],
                  "each calibrated band maps to its existing level");
        }
    }
    check(adc_reads == 0 && delays == 0, "converting sensor samples performs no ADC reads or waits");
    check(water_level_get_last_raw(&raw_diagnostic) == APP_OK && raw_diagnostic == 1234,
          "sample conversion preserves the last measured raw diagnostic");
    for (unsigned raw = 0; raw <= 4095; ++raw) {
        adc_reads = delays = 0;
        check(water_level_from_raw((uint16_t)raw, &level) == APP_OK &&
              level >= previous && level <= 1000, "all ADC codes are bounded and monotonic");
        check(adc_reads == 0 && delays == 0, "conversion remains free of ADC access and waits");
        sample = (uint16_t)raw;
        check(water_level_read(&measured) == APP_OK && measured == level &&
              adc_reads == 5 && delays == 4, "explicit sample conversion matches the measured level");
        previous = level;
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
    check(water_level_init() == APP_OK, "mock ADC initializes existing calibration");
    const WaterLevelCalibrationPoint defaults[4] = {
        {1, 41, 90}, {1850, 1850, 1850}, {2000, 2000, 2000}, {2100, 2100, 2100}
    };
    test_profile(defaults);
    const uint16_t inputs[] = {0, 41, 90, 970, 1850, 1925, 2000, 2050, 2099, 2100, 4095};
    const uint16_t expected[] = {0, 0, 0, 250, 500, 625, 750, 875, 998, 1000, 1000};
    for (unsigned i = 0; i < sizeof inputs / sizeof inputs[0]; ++i) {
        check(water_level_from_raw(inputs[i], &level) == APP_OK && level == expected[i],
              "default anchors, interpolation and endpoint clamps are unchanged");
    }
    level = 999;
    check(water_level_from_raw(65535u, &level) == APP_ERROR && level == 0,
          "out-of-range raw value is not silently clamped");
    const WaterLevelCalibrationPoint custom[4] = {
        {10, 15, 20}, {1000, 1050, 1100}, {2000, 2050, 2100}, {3000, 3050, 3100}
    };
    test_profile(custom);
    check(water_level_from_raw(510, &level) == APP_OK && level == 250,
          "conversion uses a replacement calibration, not hardcoded defaults");
    check(water_level_from_raw(1550, &level) == APP_OK && level == 625,
          "custom half-to-three-quarter interpolation");
    check(water_level_from_raw(2550, &level) == APP_OK && level == 875,
          "custom three-quarter-to-full interpolation");
    check(water_level_set_calibration(NULL) == APP_ERROR, "invalid profile disables calibration");
    level = 999;
    check(water_level_from_raw(1850, &level) == APP_NOT_READY && level == 0,
          "rejected calibration cannot be used by sample conversion");
    check(water_level_set_calibration(defaults) == APP_OK, "calibration can recover");
    water_level_clear_calibration();
    level = 999;
    check(water_level_from_raw(2000, &level) == APP_NOT_READY && level == 0,
          "clearing calibration invalidates subsequent conversions");
    printf("Water conversion: %u checks, %u failures (all 4096 ADC codes, two profiles).\n",
           checks, failures);
    return failures == 0 ? 0 : 1;
}
