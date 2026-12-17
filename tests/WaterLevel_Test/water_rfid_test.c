/* USB serial at 115200. Commands: 0/5/7/f capture, p print, s submit. */
#include <stdio.h>
#include "pico/stdlib.h"
#include "LCD1602.h"
#include "RC522.h"
#include "WaterLevel.h"
#include "replacement_sensor_estimate.h"

enum { TEST_TOLERANCE = 25, POINT_COUNT = 4 };
static const unsigned levels[POINT_COUNT] = {0, 500, 750, 1000};
static const int keys[POINT_COUNT] = {'0', '5', '7', 'f'};
static uint16_t points[POINT_COUNT];
static bool captured[POINT_COUNT];

static void print_points(void) {
    for (unsigned i = 0; i < POINT_COUNT; ++i) {
        if (captured[i]) {
            printf("%u, // %u units\n", (unsigned)points[i], levels[i]);
        } else {
            printf("%u units: capture with %c\n", levels[i], keys[i]);
        }
    }
}

static void capture_point(unsigned index) {
    water_level_clear_calibration();
    captured[index] = water_level_capture_calibration_point(&points[index]) == APP_OK;
    if (!captured[index]) {
        puts("Capture failed; hold depth steady and retry.");
        return;
    }
    print_points();
    for (unsigned i = 0; i < POINT_COUNT; ++i) {
        if (!captured[i]) { return; }
    }
    if (water_level_set_calibration(points) == APP_OK) {
        puts("Calibration active in RAM.");
    } else {
        puts("Calibration rejected: raw values must rise with depth.");
    }
}

int main(void) {
    stdio_init_all();
    bool sensor_ready = water_level_init() == APP_OK;
    bool reader_ready = rc522_init() == APP_OK;
    bool lcd_ready = lcd1602_init() == APP_OK;
    water_level_clear_calibration();
    bool have_target = false;
    uint16_t target = 0;
    absolute_time_t next_print = get_absolute_time();

    for (;;) {
        RfidUid uid;
        if (reader_ready && rc522_poll(&uid) == APP_OK) {
            AppStatus status = rc522_read_target_level(&uid, &target);
            have_target = status == APP_OK;
            printf("Card UID");
            for (unsigned i = 0; i < uid.length; ++i) { printf(" %02X", (unsigned)uid.uid[i]); }
            if (have_target) { printf(" -> target=%u\n", (unsigned)target); }
            else { printf(" -> target read failed (%d)\n", (int)status); }
        }

        int key = getchar_timeout_us(0);
        for (unsigned i = 0; i < POINT_COUNT; ++i) {
            if (key == keys[i]) { capture_point(i); }
        }
        if (key == 'p') { print_points(); }
        if (key == 's') {
            uint16_t current;
            if (have_target && water_level_read(&current) == APP_OK) {
                printf("SUBMIT: current=%u target=%u tolerance=%d -> %s\n",
                       (unsigned)current, (unsigned)target, TEST_TOLERANCE,
                       water_level_within_tolerance(current, target, TEST_TOLERANCE) ? "SUCCESS" : "FAIL");
            } else {
                puts("Scan a provisioned card and complete calibration first.");
            }
        }

        if (time_reached(next_print)) {
            next_print = make_timeout_time_ms(1000);
            uint16_t current, raw;
            AppStatus status = water_level_read(&current);
            bool have_raw = sensor_ready && water_level_get_last_raw(&raw) == APP_OK;
            printf("t=%lus", (unsigned long)(time_us_64() / 1000000));
            if (have_raw) {
                printf(" raw=%u", (unsigned)raw);
            } else { printf(" sensor_error=%d", (int)status); }
            if (status == APP_OK) { printf(" current=%u", (unsigned)current); }
            if (have_target) { printf(" target=%u", (unsigned)target); }
            if (!reader_ready) { printf(" RFID_init_failed"); }
            if (!lcd_ready) { printf(" LCD_init_failed"); }
            puts("");
            if (lcd_ready) {
                char top[17] = "Tap target card";
                char bottom[17] = "Current: --";
                if (!reader_ready) { snprintf(top, sizeof top, "RFID init error"); }
                if (have_target) { snprintf(top, sizeof top, "Target: %u", (unsigned)target); }
                if (have_raw) {
                    unsigned units = status == APP_OK ? current : estimate_water_units(raw);
                    snprintf(bottom, sizeof bottom, "Current: %u%s", units, status == APP_OK ? "" : "~");
                }
                if (lcd1602_show_lines(top, bottom) != APP_OK) { puts("LCD write failed"); }
            }
        }
        sleep_ms(50);
    }
}
