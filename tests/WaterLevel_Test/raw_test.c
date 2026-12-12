#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/stdio_usb.h"
#include "WaterLevel.h"

/* Direct-powered sensor: + to 3V3, - to GND, S to GP28 (physical pin 34).
 * No transistor control, filtering, or old calibration is applied. */
int main(void) {
    stdio_init_all();
    AppStatus init_status = water_level_init();
    water_level_clear_calibration();
    while (!stdio_usb_connected()) { sleep_ms(100); }
    puts("Water raw test: continuous 3V3 power, GP28/ADC2 signal, 500ms interval.");
    unsigned sample = 0;
    for (;;) {
        if (init_status != APP_OK) {
            printf("Water ADC initialization failed: %d\n", init_status);
        } else if (stdio_usb_connected()) {
            uint16_t raw = 0;
            AppStatus status = water_level_read_raw(&raw);
            if (status == APP_OK) {
                printf("RAW sample=%u raw=%u\n", ++sample, (unsigned)raw);
            } else {
                printf("RAW ADC error=%d\n", status);
            }
        }
        sleep_ms(500);
    }
}
