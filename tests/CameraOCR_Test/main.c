#include "StateMachine.h"

#ifdef PICO_ON_DEVICE
#include <stdio.h>
#include "pico/stdlib.h"
#include "Camera.h"
#include "LCD1602.h"

static int stop_with_error(const char *message) {
    puts(message);
    if (lcd1602_show_text(message) != APP_OK) {
        puts("LCD error while displaying initialization failure.");
    }
    camera_deinit();
    return 1;
}
#endif

int main(void) {
    StateMachine machine;
    state_machine_init(&machine);
#ifdef PICO_ON_DEVICE
    /* Camera/LCD use the same existing I2C1 configuration. All operations are
     * sequential; no LCD writes occur during capture or sensor setup. */
    stdio_init_all();
    AppStatus camera_status = camera_init();
    if (lcd1602_init() != APP_OK) {
        puts("LCD initialization failed; camera stopped.");
        camera_deinit();
        return 1;
    }
    if (camera_status != APP_OK) { return stop_with_error("Camera error"); }
    bool display_valid = false;
    AppStatus displayed_status = APP_OK;
    for (;;) {
        AppStatus status = camera_capture();
        camera_release_frame();
        const char *message = "OCR pending";
        if (status != APP_OK) {
            printf("Camera capture failed: %d\n", status);
            message = "Capture failed";
        }
        if (!display_valid || status != displayed_status) {
            if (lcd1602_show_lines(message, "") != APP_OK) {
                printf("LCD write failed; camera stopped.\n");
                camera_deinit();
                return 1;
            }
            displayed_status = status;
            display_valid = true;
        }
        sleep_ms(500);
    }
#else
    return (int)state_machine_state(&machine);
#endif
}
