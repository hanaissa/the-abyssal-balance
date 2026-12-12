#include <stdio.h>
#include "hardware/adc.h"
#include "pico/stdlib.h"
#include "pico/stdio_usb.h"

/* Standalone diagnostic. No production drivers, calibration, power switching,
 * filtering, or output GPIOs. RP2040 has one ADC, so each pair is sequential. */
enum { POT_GPIO = 26, WATER_GPIO = 28, PAIRS = 360, INTERVAL_US = 500000 };

static uint16_t read_channel(unsigned channel, uint16_t *discarded) {
    adc_select_input(channel);
    *discarded = adc_read();
    return adc_read();
}

int main(void) {
    stdio_init_all();
    adc_init();
    adc_gpio_init(POT_GPIO);
    adc_gpio_init(WATER_GPIO);
    for (;;) {
        while (!stdio_usb_connected()) { sleep_ms(100); }
        puts("READY dual ADC: GP26/ADC0 + GP28/ADC2; first conversion discarded after each switch. Send s.");
        int command;
        do {
            command = getchar_timeout_us(100000);
        } while (stdio_usb_connected() && command != 's');
        if (command != 's') { continue; }

        const uint64_t start = time_us_64();
        puts("BEGIN pairs=360 interval_ms=500 duration_s=180");
        for (unsigned i = 0; i < PAIRS; ++i) {
            uint16_t pot_discard, water_discard;
            uint64_t pair_start = time_us_64();
            uint16_t pot = read_channel(0, &pot_discard);
            uint16_t water = read_channel(2, &water_discard);
            uint64_t pair_end = time_us_64();
            printf("PAIR sample=%u ms=%llu pot=%u water=%u pot_discard=%u water_discard=%u dt_us=%llu\n",
                   i + 1, (unsigned long long)((pair_start - start) / 1000),
                   (unsigned)pot, (unsigned)water,
                   (unsigned)pot_discard, (unsigned)water_discard,
                   (unsigned long long)(pair_end - pair_start));
            sleep_until(from_us_since_boot(start + (uint64_t)(i + 1) * INTERVAL_US));
        }
        puts("END pairs=360 duration_s=180");
    }
}
