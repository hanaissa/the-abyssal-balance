#include <stdio.h>
#include "hardware/adc.h"
#include "pico/stdlib.h"
#include "pico/stdio_usb.h"
#include "AppConfig.h"

/* Standalone diagnostic. No production drivers, calibration, power switching,
 * filtering, or output GPIOs. RP2040 has one ADC, so each pair is sequential. */
enum { PAIRS = 360, INTERVAL_US = 500000 };

static uint16_t read_channel(unsigned channel, uint16_t *discarded) {
    adc_select_input(channel);
    *discarded = adc_read();
    return adc_read();
}

int main(void) {
    stdio_init_all();
    adc_init();
    adc_gpio_init(PIN_POTENTIOMETER);
    adc_gpio_init(PIN_WATER_LEVEL);
    for (;;) {
        while (!stdio_usb_connected()) { sleep_ms(100); }
        printf("READY dual ADC: GP%u/ADC%u + GP%u/ADC%u; first conversion discarded after each switch. Send s.\n",
               (unsigned)PIN_POTENTIOMETER, (unsigned)(PIN_POTENTIOMETER - 26),
               (unsigned)PIN_WATER_LEVEL, (unsigned)(PIN_WATER_LEVEL - 26));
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
            uint16_t pot = read_channel(PIN_POTENTIOMETER - 26, &pot_discard);
            uint16_t water = read_channel(PIN_WATER_LEVEL - 26, &water_discard);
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
