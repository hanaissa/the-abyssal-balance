#include <stdio.h>
#include "AppConfig.h"
#include "hardware/adc.h"
#include "pico/stdlib.h"

/* Keep external pump and UV power off. This test never drives those pins. */
int main(void) {
    stdio_init_all();
    adc_init();
    adc_gpio_init(PIN_WATER_LEVEL);

    uint32_t previous = time_us_32();
    uint32_t elapsed_ms = 0;
    puts("Time_ms,Raw_ADC");
    for (;;) {
        adc_select_input(PIN_WATER_LEVEL - 26);
        (void)adc_read();
        uint16_t raw = adc_read();
        printf("%lu,%u\n", (unsigned long)elapsed_ms, (unsigned)raw);

        uint32_t now = time_us_32();
        while (now - previous < 500000u) {
            sleep_ms(1);
            now = time_us_32();
        }
        elapsed_ms += (now - previous) / 1000u;
        previous = now;
    }
}
