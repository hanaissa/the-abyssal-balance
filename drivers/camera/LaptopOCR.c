#include "OCR.h"
#include <stddef.h>
#include <stdio.h>

static bool ready;
static bool busy;
static OCRConfig settings;
static OCRDiagnostics diagnostics;

/* NOT IN CURRICULUM: existing Pico SDK build conditional; approved laptop OCR scope. */
#if defined(ABYSSAL_USE_PICO_SDK) && ABYSSAL_USE_PICO_SDK
#include "pico/stdlib.h"
/* NOT IN CURRICULUM: pico/stdio_usb.h; approved USB image/text transport. */
#include "pico/stdio_usb.h"

static const uint8_t *active_data;
static uint32_t active_length, sent, started, request_id;
static bool waiting;
static char reply[300];
static unsigned reply_length;
static bool reply_overflow;

static uint32_t checksum(const uint8_t *data, uint32_t length) {
    uint32_t crc = 0xffffffffu;
    for (uint32_t i = 0; i < length; ++i) {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0);
        }
    }
    return crc ^ 0xffffffffu;
}

static bool starts_with(const char *text, const char *prefix) {
    for (unsigned i = 0; prefix[i]; ++i) {
        if (text[i] != prefix[i]) { return false; }
    }
    return true;
}

static AppStatus parse_reply(char *buffer, uint16_t capacity) {
    bool success = starts_with(reply, "OCR_RESULT ");
    bool failure = starts_with(reply, "OCR_ERROR ");
    if (!success && !failure) { return APP_NOT_READY; }
    unsigned i = success ? 11 : 10;
    uint32_t id = 0;
    unsigned digits = 0;
    while (reply[i] >= '0' && reply[i] <= '9') {
        unsigned digit = (unsigned)(reply[i++] - '0');
        if (id > (0xffffffffu - digit) / 10) { return APP_NOT_READY; }
        id = id * 10 + digit;
        ++digits;
    }
    if (!digits || id != request_id) { return APP_NOT_READY; }
    if (failure && reply[i] == '\0') { busy = false; return APP_ERROR; }
    if (!success || reply[i++] != ' ' || !reply[i]) { return APP_NOT_READY; }
    unsigned length = 0;
    while (reply[i + length]) { ++length; }
    busy = false;
    if (length >= capacity || length > 255) { return APP_ERROR; }
    for (unsigned j = 0; j <= length; ++j) { buffer[j] = reply[i + j]; }
    diagnostics.lines = 1;
    return APP_OK;
}

AppStatus ocr_read_frame(const CameraFrame *frame, char *buffer, uint16_t capacity) {
    if (!buffer || !capacity) { return APP_ERROR; }
    buffer[0] = '\0';
    if (!ready) { return APP_NOT_READY; }
    if (!frame || !frame->data || frame->width != CAMERA_FRAME_WIDTH ||
        frame->height != CAMERA_FRAME_HEIGHT || frame->length != CAMERA_FRAME_BYTES) {
        busy = false;
        return APP_ERROR;
    }
    unsigned width = (settings.rotation & 1) ? frame->height : frame->width;
    unsigned height = (settings.rotation & 1) ? frame->width : frame->height;
    if ((unsigned)settings.x + settings.width > width ||
        (unsigned)settings.y + settings.height > height) { busy = false; return APP_ERROR; }
    /* NOT IN CURRICULUM: stdio_usb_connected; approved USB transport. */
    if (!stdio_usb_connected()) { busy = false; return APP_ERROR; }
    if (!busy) {
        ++request_id;
        if (!request_id) { ++request_id; }
        active_data = frame->data;
        active_length = frame->length;
        sent = 0;
        waiting = false;
        reply_length = 0;
        reply_overflow = false;
        started = time_us_32();
        busy = true;
        printf("OCR_REQUEST %lu %u %u %u %u %u %u %u\n", (unsigned long)request_id,
               settings.rotation, settings.x, settings.y, settings.width, settings.height,
               settings.light_text, settings.single_line);
        printf("ABYSSAL_RGB565 1 %u %u %lu %08lX\n", frame->width, frame->height,
               (unsigned long)frame->length, (unsigned long)checksum(frame->data, frame->length));
    }
    if (frame->data != active_data || frame->length != active_length ||
        (uint32_t)(time_us_32() - started) >= 120000000u) {
        busy = false;
        return APP_ERROR;
    }
    if (sent < active_length) {
        uint32_t count = active_length - sent;
        if (count > 256) { count = 256; }
        /* NOT IN CURRICULUM: stdio_put_string and byte-to-char view; approved binary USB output. */
        stdio_put_string((const char *)active_data + sent, (int)count, false, false);
        sent += count;
        return APP_NOT_READY;
    }
    if (!waiting) {
        /* NOT IN CURRICULUM: stdio_put_string; approved binary frame trailer. */
        stdio_put_string("\nEND_RGB565\n", 12, false, false);
        waiting = true;
    }
    for (unsigned count = 0; count < 512; ++count) {
        /* NOT IN CURRICULUM: getchar_timeout_us; approved nonblocking USB reply input. */
        int ch = getchar_timeout_us(0);
        if (ch < 0) { break; }
        if (ch == '\r') { }
        else if (ch == '\n') {
            if (!reply_overflow) {
                reply[reply_length] = '\0';
                AppStatus status = parse_reply(buffer, capacity);
                reply_length = 0;
                if (status != APP_NOT_READY) { return status; }
            }
            reply_length = 0;
            reply_overflow = false;
        } else if (ch < 32 || ch > 126 || reply_length + 1 >= sizeof reply) {
            reply_overflow = true;
        } else { reply[reply_length++] = (char)ch; }
    }
    return APP_NOT_READY;
}
/* NOT IN CURRICULUM: existing Pico/host build selection; approved laptop OCR scope. */
#else
AppStatus ocr_read_frame(const CameraFrame *frame, char *buffer, uint16_t capacity) {
    (void)frame;
    if (!buffer || !capacity) { return APP_ERROR; }
    buffer[0] = '\0';
    return APP_UNSUPPORTED;
}
#endif

void ocr_cancel(void) { busy = false; }
bool ocr_is_busy(void) { return busy; }

AppStatus ocr_init(void) {
    ready = true;
    busy = false;
    settings.x = 0; settings.y = 0; settings.width = 0; settings.height = 0;
    settings.rotation = 0; settings.light_text = false; settings.single_line = true;
    diagnostics.components = 0; diagnostics.glyphs = 0; diagnostics.lines = 0;
    diagnostics.rejected = 0; diagnostics.minimum_confidence = 0;
    return APP_OK;
}

AppStatus ocr_configure(const OCRConfig *config) {
    if (!config || config->rotation > 3 || (!config->width != !config->height) ||
        (!config->width && (config->x || config->y))) { return APP_ERROR; }
    if (!ready) { return APP_NOT_READY; }
    busy = false;
    settings = *config;
    return APP_OK;
}

AppStatus ocr_get_diagnostics(OCRDiagnostics *result) {
    if (!result) { return APP_ERROR; }
    *result = diagnostics;
    return ready ? APP_OK : APP_NOT_READY;
}

AppStatus ocr_read_text(char *buffer, uint16_t capacity) {
    if (!buffer || !capacity) { return APP_ERROR; }
    buffer[0] = '\0';
    CameraFrame frame;
    AppStatus status = camera_get_frame(&frame);
    if (status != APP_OK) { busy = false; return status; }
    return ocr_read_frame(&frame, buffer, capacity);
}
