#include "OCR.h"
#include <stdio.h>

static uint8_t pixels[CAMERA_FRAME_BYTES];
static uint32_t clock_us;
static unsigned sent_bytes, failures;
static bool connected = true;
static const char *input = "";

static void check(bool condition, const char *name) {
    if (!condition) { printf("FAIL %s\n", name); ++failures; }
}
static bool equal(const char *a, const char *b) {
    for (unsigned i = 0; ; ++i) {
        if (a[i] != b[i]) { return false; }
        if (!a[i]) { return true; }
    }
}
uint32_t time_us_32(void) { return clock_us; }
/* NOT IN CURRICULUM: mocked USB APIs; approved laptop OCR protocol tests. */
bool stdio_usb_connected(void) { return connected; }
/* NOT IN CURRICULUM: mocked stdio_put_string; approved USB transport test. */
int stdio_put_string(const char *data, int length, bool newline, bool translate) {
    (void)data; (void)newline; (void)translate;
    sent_bytes += (unsigned)length;
    return length;
}
/* NOT IN CURRICULUM: mocked getchar_timeout_us; approved USB input test. */
int getchar_timeout_us(uint32_t timeout) {
    (void)timeout;
    if (!*input) { return -1; }
    return *input++;
}
AppStatus camera_get_frame(CameraFrame *frame) {
    frame->data = pixels; frame->width = 320; frame->height = 240;
    frame->length = sizeof pixels;
    return APP_OK;
}
static void transfer(char *text) {
    sent_bytes = 0;
    for (unsigned i = 0; i < 602; ++i) {
        ocr_read_text(text, 256);
    }
    check(sent_bytes == CAMERA_FRAME_BYTES + 12, "one complete binary frame and trailer");
}
int main(void) {
    char text[256];
    text[0] = 'x';
    check(ocr_read_text(text, sizeof text) == APP_NOT_READY && !text[0], "before init");
    ocr_init();
    transfer(text);
    input = "OCR_RESULT 999 Wrong\nOCR_RESULT 1 Hello 123\n";
    check(ocr_read_text(text, sizeof text) == APP_OK && equal(text, "Hello 123"),
          "ignore stale reply and preserve lowercase");
    check(!ocr_is_busy(), "success ends job");

    transfer(text);
    input = "OCR_RESULT 2 Wrong\n";
    ocr_cancel();
    check(!ocr_is_busy(), "cancel");
    transfer(text);
    input = "OCR_RESULT 2 Old\nOCR_RESULT 3 New\n";
    check(ocr_read_text(text, sizeof text) == APP_OK && equal(text, "New"), "cancelled ID stays stale");

    transfer(text);
    input = "OCR_RESULT 4 Hello\n";
    check(ocr_read_text(text, 3) == APP_ERROR && !text[0], "no truncation");
    transfer(text);
    input = "OCR_ERROR 5\n";
    check(ocr_read_text(text, sizeof text) == APP_ERROR && !text[0], "explicit host failure");

    transfer(text);
    clock_us += 120000000u;
    check(ocr_read_text(text, sizeof text) == APP_ERROR && !text[0] && !ocr_is_busy(), "deadline");
    connected = false;
    check(ocr_read_text(text, sizeof text) == APP_ERROR, "unplugged laptop");
    connected = true;
    clock_us = 0xffff0000u;
    transfer(text);
    clock_us += 100000u;
    input = "OCR_RESULT 7 Wrapped\n";
    check(ocr_read_text(text, sizeof text) == APP_OK && equal(text, "Wrapped"), "timestamp wrap");
    transfer(text);
    input = "OCR_RESULT 42949672960 Overflow\nOCR_RESULT 8 Safe\n";
    check(ocr_read_text(text, sizeof text) == APP_OK && equal(text, "Safe"), "ID overflow rejected");
    transfer(text);
    input = "OCR_RESULT 9 Bad\001\nOCR_RESULT 9 Good\n";
    check(ocr_read_text(text, sizeof text) == APP_OK && equal(text, "Good"), "control characters rejected");
    check(ocr_read_text(NULL, sizeof text) == APP_ERROR, "null output rejected");
    check(ocr_read_text(text, 0) == APP_ERROR, "empty output rejected");
    printf("Laptop bridge failures: %u\n", failures);
    return failures ? 1 : 0;
}
