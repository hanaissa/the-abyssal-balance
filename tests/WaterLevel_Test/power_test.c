#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/stdio_usb.h"
#include "WaterLevel.h"

/* Sensor-only diagnostic: camera must be disconnected from GP0.
 * GP0 -> 470 ohm -> NPN base; 10k base pulldown; emitter to GND;
 * collector to sensor ground; sensor + to 3V3 and signal to GP28 (ADC2).
 * Off-state readings are not water measurements with this ground switch.
 */
enum { POWER_PIN = 0, SETTLE_MS = 100, OFF_MS = 400 };

int main(void) {
    stdio_init_all();
    gpio_init(POWER_PIN);
    gpio_put(POWER_PIN, false);
    gpio_set_dir(POWER_PIN, GPIO_OUT);
    if (water_level_init() != APP_OK) {
        for (;;) { puts("Water ADC initialization failed"); sleep_ms(1000); }
    }
    /* Report raw data only: replacement sensor calibration is not validated. */
    water_level_clear_calibration();
    while (!stdio_usb_connected()) { sleep_ms(100); }
    puts("Water switched-power test: GP0 power, GP28/ADC2 signal, camera disconnected, raw ADC only.");
    puts("Stability test: power on 100ms before one raw ADC sample; off 400ms.");
    unsigned sequence = 0;
    for (;;) {
        if (!stdio_usb_connected()) {
            gpio_put(POWER_PIN, false);
            sleep_ms(100);
            continue;
        }
        gpio_put(POWER_PIN, true);
        sleep_ms(SETTLE_MS);
        uint16_t raw = 0;
        AppStatus status = water_level_read_raw(&raw);
        gpio_put(POWER_PIN, false);
        if (status == APP_OK) {
            printf("PULSED sample=%u raw=%u\n", ++sequence, (unsigned)raw);
        } else {
            printf("PULSED ADC error=%d\n", status);
        }
        sleep_ms(OFF_MS);
    }
}
