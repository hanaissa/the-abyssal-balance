#include <stdio.h>
#include "pico/stdlib.h"
#include "Buttons.h"
#include "UV_LED.h"

enum { UV_TEST_DURATION_MS = 10000 };

int main(void) {
    stdio_init_all();
    if (uv_led_init() != APP_OK || buttons_init() != APP_OK) {
        printf("FAIL: UV LED or button initialization.\n");
        return 1;
    }
    printf("UV LED test on GP22. Press Submit for a %d-second pulse.\n",
           UV_TEST_DURATION_MS / 1000);
    while (true) {
        ButtonEvents buttons;
        if (buttons_poll_debounced(&buttons) != APP_OK) {
            uv_led_set(false);
            printf("FAIL: Button read.\n");
            return 1;
        }
        if (buttons.submit_pressed && !buttons.reset_pressed) {
            printf("UV LED ON\n");
            if (uv_led_set(true) != APP_OK) {
                uv_led_set(false);
                printf("FAIL: UV LED control.\n");
                return 1;
            }
            sleep_ms(UV_TEST_DURATION_MS);
            if (uv_led_set(false) != APP_OK) {
                printf("FAIL: UV LED control.\n");
                return 1;
            }
            printf("UV LED OFF\n");
        }
    }
}
