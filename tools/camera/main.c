/* USB photo preview and capture API checks. Recognition runs in laptop.py. */
#include <stdio.h>
#include "pico/stdlib.h"
/* NOT IN CURRICULUM: pico/stdio_usb.h; approved USB photo preview transport. */
#include "pico/stdio_usb.h"
#include "Camera.h"
#include "crc32.h"

static void finish(void) {
    camera_deinit();
    /* NOT IN CURRICULUM: stdio_flush; approved USB photo preview transport. */
    stdio_flush();
    for (;;) { sleep_ms(100); }
}
static void report(void) {
    CameraDiagnostics diagnostics;
    camera_get_diagnostics(&diagnostics);
    printf("CAPTURE_DIAG received=%lu/%u status=%d starts=%u ends=%u HREF_rows=%u\n",
           (unsigned long)diagnostics.bytes_received, CAMERA_FRAME_BYTES,
           diagnostics.capture_status, diagnostics.frame_starts,
           diagnostics.frame_ends, diagnostics.observed_rows);
}
int main(void) {
    stdio_init_all();
    /* NOT IN CURRICULUM: stdio_usb_connected; approved USB photo preview transport. */
    while (!stdio_usb_connected()) { sleep_ms(100); }
    sleep_ms(500);
    printf("Camera driver preview: native 320x240 RGB565; external pump power OFF.\n");
    printf("Capture implementation: drivers/camera/Camera.c; normal PCLK, scaler delay zero.\n");
    printf("Image preview only; laptop.py performs handwriting recognition on the laptop.\n");
    printf("Check module supply/logic, RESET HIGH, PWDN LOW, shared I2C pull-ups at 3.3V.\n");
    printf("Send c after checking wiring for scene, or t for internal color bars. One RGB565 frame.\n");
    int command;
    command = 0;
    while (command != 'c' && command != 't') {
        /* NOT IN CURRICULUM: getchar_timeout_us; approved USB command input. */
        command = getchar_timeout_us(10000);
    }
    CameraFrame frame;
    if (camera_capture() != APP_NOT_READY || camera_get_frame(NULL) != APP_ERROR ||
        camera_get_frame(&frame) != APP_NOT_READY || frame.data != NULL) {
        printf("ERROR camera API boundary check failed.\n"); finish();
    }
    printf("Driver checks passed: capture before init and NULL/empty frame rejection.\n");
    if (camera_init() != APP_OK || camera_init() != APP_OK) {
        printf("ERROR camera driver initialization failed.\n"); finish();
    }
    if (command == 't' && camera_set_color_bars(true) != APP_OK) {
        printf("ERROR enabling internal color bars.\n"); finish();
    }
    printf("%s\n", command == 't' ? "MODE internal DSP bars; NOT a scene photo." : "MODE actual scene.");
    // Exercise repeated capture and explicit release with one allocation/init.
    for (unsigned attempt = 0; attempt < 2; ++attempt) {
        /* NOT IN CURRICULUM: stdio_flush; approved USB photo preview transport. */
        stdio_flush();
        AppStatus status = camera_capture();
        report();
        if (status != APP_OK || camera_get_frame(&frame) != APP_OK) {
            printf("ERROR camera driver capture failed; no image saved.\n"); finish();
        }
        if (attempt == 0) {
            camera_release_frame();
            if (camera_get_frame(&frame) != APP_NOT_READY || frame.data != NULL) {
                printf("ERROR released frame remained accessible.\n"); finish();
            }
        }
    }
    printf("Driver repeat-capture and release checks passed.\n");
    printf("ABYSSAL_RGB565 1 %u %u %lu %08lX\n", frame.width, frame.height,
           (unsigned long)frame.length, (unsigned long)image_crc32(frame.data, frame.length));
    /* NOT IN CURRICULUM: stdio_usb_connected; approved USB photo preview transport. */
    for (size_t offset = 0; offset < frame.length && stdio_usb_connected(); offset += 256) {
        size_t count = frame.length - offset;
        if (count > 256) { count = 256; }
        /* NOT IN CURRICULUM: stdio_put_string; approved USB photo preview transport. */
        stdio_put_string((const char *)frame.data + offset, (int)count, false, false);
    }
    static const char trailer[] = "\nEND_RGB565\n";
    /* NOT IN CURRICULUM: stdio_put_string; approved USB photo preview transport. */
    stdio_put_string(trailer, sizeof trailer - 1, false, false);
    camera_deinit();
    if (camera_get_frame(&frame) != APP_NOT_READY || frame.data != NULL) {
        printf("ERROR deinitialized frame remained accessible.\n");
    }
    printf("Driver test finished. Reconnect USB normally to repeat.\n");
    finish();
}
