/* Water sensor calibration over USB serial (any baud rate).
 *
 * Fill the tank to a mark, wait for the water to settle, then send:
 *   0  sensor dry            (level 0)
 *   5  sensor tip just wet   (level 500)
 *   7  sensor 50% wet        (level 750)
 *   1  sensor fully wet      (level 1000)
 *   r  print one live reading      p  print the result line again
 * Each mark waits until the reading has stopped moving: the last 5 seconds
 * of readings must lie within SETTLE_MAX_RANGE raw counts. (Right after the
 * sensor gets wet its reading starts high and sinks for about 15 seconds;
 * recording too early gave values far above what the game reads later.)
 * It then records their average. Any key cancels a measurement. After all
 * four marks the program prints one line to paste over WATER_CALIBRATION_RAW
 * in include/AppConfig.h. Pumps stay off; fill and drain by hand. */
#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/stdio_usb.h"
#include "AppConfig.h"
#include "Pump.h"
#include "WaterLevel.h"

static const char keys[WATER_LEVEL_CALIBRATION_POINTS] = {'0', '5', '7', '1'};
static const char *const names[WATER_LEVEL_CALIBRATION_POINTS] = {
    "dry (0)", "tip just wet (500)", "50% wet (750)", "fully wet (1000)"};
static uint16_t marks[WATER_LEVEL_CALIBRATION_POINTS];

enum {
    READ_INTERVAL_MS = 250,
    SETTLE_WINDOW = 20,          /* 20 readings x 250 ms = the last 5 seconds */
    SETTLE_MAX_RANGE = 5,        /* raw counts allowed across that window */
    SETTLE_TIMEOUT_MS = 90000,   /* give up waiting after 90 seconds */
    PRINT_EVERY = 4              /* print progress once per second */
};

/* Wait until the reading stops moving, then return the window's average.
 * APP_OK: settled. APP_NOT_READY: timed out (result is the latest 5-second
 * average). APP_CANCELLED: a key was pressed. APP_ERROR: sensor failure. */
static AppStatus capture_settled(uint16_t *result) {
    uint16_t window[SETTLE_WINDOW];
    unsigned count = 0;
    uint32_t start = to_ms_since_boot(get_absolute_time());
    for (;;) {
        uint16_t level = 0, raw = 0;
        (void)water_level_read(&level);
        if (water_level_get_last_raw(&raw) != APP_OK) { return APP_ERROR; }
        window[count % SETTLE_WINDOW] = raw;
        ++count;
        uint32_t elapsed = to_ms_since_boot(get_absolute_time()) - start;
        if (count >= SETTLE_WINDOW) {
            uint16_t low = window[0], high = window[0];
            uint32_t sum = 0;
            for (unsigned i = 0; i < SETTLE_WINDOW; ++i) {
                if (window[i] < low) { low = window[i]; }
                if (window[i] > high) { high = window[i]; }
                sum += window[i];
            }
            *result = (uint16_t)((sum + SETTLE_WINDOW / 2) / SETTLE_WINDOW);
            if (high - low <= SETTLE_MAX_RANGE) {
                printf("  settled after %lu s (last 5 s: %u..%u)\n",
                       (unsigned long)(elapsed / 1000u), (unsigned)low, (unsigned)high);
                return APP_OK;
            }
            if (elapsed >= SETTLE_TIMEOUT_MS) {
                printf("  WARNING: still moving after %lu s (last 5 s: %u..%u)\n",
                       (unsigned long)(elapsed / 1000u), (unsigned)low, (unsigned)high);
                return APP_NOT_READY;
            }
        }
        if (count % PRINT_EVERY == 0) {
            printf("  %2lu s  raw=%u  (waiting for it to stop moving; any key cancels)\n",
                   (unsigned long)(elapsed / 1000u), (unsigned)raw);
        }
        if (getchar_timeout_us(0) >= 0) { return APP_CANCELLED; }
        sleep_ms(READ_INTERVAL_MS);
    }
}
static bool captured[WATER_LEVEL_CALIBRATION_POINTS];

static void print_help(void) {
    puts("\nWater calibration. Fill to a mark, wait for still water, then send:");
    for (unsigned i = 0; i < WATER_LEVEL_CALIBRATION_POINTS; ++i) {
        printf("  %c = %s%s\n", keys[i], names[i], captured[i] ? "  [done]" : "");
    }
    puts("  r = live reading, p = print result line");
}

static void print_result(void) {
    for (unsigned i = 0; i < WATER_LEVEL_CALIBRATION_POINTS; ++i) {
        if (!captured[i]) {
            printf("Still missing: %s (send %c)\n", names[i], keys[i]);
            return;
        }
    }
    for (unsigned i = 1; i < WATER_LEVEL_CALIBRATION_POINTS; ++i) {
        if (marks[i] <= marks[i - 1]) {
            printf("WARNING: %s (%u) is not above %s (%u). Re-measure these marks.\n",
                   names[i], (unsigned)marks[i], names[i - 1], (unsigned)marks[i - 1]);
            return;
        }
    }
    puts("\nPaste this line into include/AppConfig.h, replacing the old one:");
    printf("#define WATER_CALIBRATION_RAW { %u, %u, %u, %u }\n\n",
           (unsigned)marks[0], (unsigned)marks[1], (unsigned)marks[2], (unsigned)marks[3]);
}

int main(void) {
    pump_init();
    pump_stop();
    stdio_init_all();
    AppStatus status = water_level_init();
    while (!stdio_usb_connected()) { sleep_ms(100); }
    sleep_ms(500);
    if (status != APP_OK) { printf("Water sensor init failed: %d\n", (int)status); }
    printf("Sensor power: %s\n", WATER_SENSOR_SWITCHED_POWER ?
           "switched from GP2 (sensor + on GP2)" : "always on (sensor + on 3V3)");
    print_help();
    for (;;) {
        int key = getchar_timeout_us(100000);
        if (key < 0) { continue; }
        if (key == 'r') {
            uint16_t raw = 0, level = 0;
            status = water_level_read(&level);
            if (water_level_get_last_raw(&raw) == APP_OK) {
                printf("raw=%u level(current table)=%u\n", (unsigned)raw, (unsigned)level);
            } else {
                printf("Reading failed: %d\n", (int)status);
            }
        } else if (key == 'p') {
            print_result();
        } else if (key == 'h' || key == '?') {
            print_help();
        } else {
            for (unsigned i = 0; i < WATER_LEVEL_CALIBRATION_POINTS; ++i) {
                if (key != keys[i]) { continue; }
                printf("Measuring %s ... keep the water still.\n", names[i]);
                uint16_t value = 0;
                status = capture_settled(&value);
                if (status == APP_OK || status == APP_NOT_READY) {
                    marks[i] = value;
                    captured[i] = true;
                    printf("Recorded %s: raw=%u%s\n", names[i], (unsigned)value,
                           status == APP_OK ? "" : "  (not settled; send the key again to redo)");
                } else if (status == APP_CANCELLED) {
                    puts("Measurement cancelled.");
                } else {
                    puts("Measurement failed: sensor error. Try again.");
                }
                bool all = true;
                for (unsigned j = 0; j < WATER_LEVEL_CALIBRATION_POINTS; ++j) { all = all && captured[j]; }
                if (all) { print_result(); } else { print_help(); }
            }
        }
    }
}
