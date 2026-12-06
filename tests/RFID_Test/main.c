#include <stdio.h>
#include "pico/stdlib.h"
#include "RC522.h"

int main(void) {
    stdio_init_all();
    /* NOT IN CURRICULUM: rc522_init depends on the approved RFID SPI/library. */
    if (rc522_init() != APP_OK) {
        printf("RFID initialization failed.\n");
        return 1;
    }
    while (true) {
        RfidUid uid;
        /* NOT IN CURRICULUM: rc522_poll depends on the approved RFID SPI/library. */
        AppStatus status = rc522_poll(&uid);
        if (status == APP_OK) {
            uint16_t target;
            /* NOT IN CURRICULUM: rc522_read_target_level uses the approved RFID library. */
            status = rc522_read_target_level(&uid, &target);
            if (status == APP_OK) {
                printf("Target: %u\n", (unsigned)target);
            } else {
                printf("Card read failed or target is invalid (status %d).\n", status);
            }
        } else if (status != APP_NOT_READY) {
            printf("RFID error (status %d).\n", status);
        }
        sleep_ms(100);
    }
}
