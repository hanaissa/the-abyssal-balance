#include "AppConfig.h"
#include "pico/stdlib.h"

int main(void) {
    gpio_init(PIN_PUMP_FILL_ENABLE);
    gpio_init(PIN_PUMP_DRAIN_ENABLE);
    gpio_put(PIN_PUMP_FILL_ENABLE, false);
    gpio_put(PIN_PUMP_DRAIN_ENABLE, false);
    gpio_set_dir(PIN_PUMP_FILL_ENABLE, GPIO_OUT);
    gpio_set_dir(PIN_PUMP_DRAIN_ENABLE, GPIO_OUT);

    gpio_put(PIN_PUMP_DRAIN_ENABLE, true);
    sleep_ms(2000);
    gpio_put(PIN_PUMP_DRAIN_ENABLE, false);

    for (;;) {
        tight_loop_contents();
    }
}
