#include <stdio.h>
#include "pico/stdlib.h"
#include "LCD1602.h"
#include "WaterLevel.h"
#include "replacement_sensor_estimate.h"

int main(void) {
    stdio_init_all();
    if (lcd1602_init() != APP_OK) {
        for (;;) {
            puts("LCD initialization failed");
            sleep_ms(1000);
        }
    }
    if (water_level_init() != APP_OK) {
        lcd1602_show_lines("Water test", "Sensor init err");
        for (;;) { sleep_ms(1000); }
    }

    for (;;) {
        uint16_t ignored, raw;
        char top[17] = "Current: --";
        char bottom[17] = "Sensor read err";
        if (water_level_read(&ignored) == APP_OK && water_level_get_last_raw(&raw) == APP_OK) {
            snprintf(top, sizeof top, "Current: %u%%", (estimate_water_units(raw) + 5) / 10);
            snprintf(bottom, sizeof bottom, "ADC: %u", (unsigned)raw);
            printf("raw=%u %s\n", (unsigned)raw, top);
        }
        if (lcd1602_show_lines(top, bottom) != APP_OK) { puts("LCD write failed"); }
        sleep_ms(500);
    }
}
