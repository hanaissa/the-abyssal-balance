/* USB preview and hardware API checks. The capture implementation is entirely
 * in drivers/camera; the station does not need this executable or a computer. */
#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/stdio_usb.h"
#include "Camera.h"
#include "CameraTransport.h"
#include "response.h"
#include "LCD1602.h"
#include "Buttons.h"
#include "Pump.h"
#include "UV_LED.h"

static void finish(void) {
    camera_deinit();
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
static void display(const char *first, const char *second) {
    // NOT IN CURRICULUM: Step 6 approved two-row write through the existing LCD driver.
    if (lcd1602_show_lines(first, second) != APP_OK) {
        printf("ERROR LCD write failed.\n");
        finish();
    }
}

static void receive_result(const uint8_t *id, uint32_t frame_crc) {
    uint8_t line[RESPONSE_CAPACITY];
    unsigned size;
    char text[33], first[17], second[17];
    const char *error = read_line(line, RESPONSE_CAPACITY, &size, 30000000u);
    if (error == NULL) error = decode_response(line, size, id, frame_crc, text);
    if (error != NULL) display(error, "");
    else {
        split_rows(text, first, second);
        display(first, second);
    }
}

/* Standalone session servicing never performs LCD or camera operations from
 * inside the sender. Pending SYNC is acknowledged only after frame release. */
typedef struct {
    CameraTransport transport;
    ResponseLine line;
    bool pending_sync, reset, input_error;
} PreviewSession;

static void preview_stop(void) {
    /* NOT IN CURRICULUM: reuse approved existing pump_stop/L298N OFF path; no movement. */
    pump_stop();
    (void)uv_led_set(false);
}
static bool sync_line(const ResponseLine *line) {
    const char prefix[] = "SYNC1 ";
    if (line->size != 22) { return false; }
    for (unsigned i = 0; i < 6; ++i) {
        if (line->data[i] != (uint8_t)prefix[i]) { return false; }
    }
    return true;
}
static bool preview_service(void *context) {
    PreviewSession *session = context;
    ButtonEvents buttons = {false,false};
    if (buttons_poll(&buttons) != APP_OK) { session->input_error = true; }
    if (buttons.reset_pressed) { session->reset = true; }
    if (session->reset || session->input_error) { preview_stop(); return false; }
    /* NOT IN CURRICULUM: Stage 4A approved existing USB connection/read APIs. */
    if (!stdio_usb_connected()) { preview_stop(); return false; }
    if (session->transport.state == CAMERA_SENDING) {
        for (unsigned i = 0; i < RESPONSE_CAPACITY; ++i) {
            /* NOT IN CURRICULUM: approved getchar_timeout_us, bounded zero-wait drain. */
            int byte = getchar_timeout_us(0);
            if (byte < 0) { return true; }
            AppStatus status = response_line_feed(&session->line,byte);
            if (status == APP_OK && sync_line(&session->line)) {
                session->pending_sync = true;
                preview_stop();
                return false;
            }
            if (status != APP_NOT_READY) { response_line_reset(&session->line); }
        }
    }
    return true;
}
static bool wrong_frame_reply(const char *error) {
    const char expected[] = "Wrong frame";
    for (unsigned i = 0; i < sizeof expected; ++i) {
        if (error[i] != expected[i]) { return false; }
    }
    return true;
}
static void run_sessions(void) {
    PreviewSession session;
    camera_transport_init(&session.transport);
    response_line_reset(&session.line);
    session.pending_sync = session.reset = session.input_error = false;
    /* First S was consumed by the existing standalone command dispatcher. */
    (void)response_line_feed(&session.line,'S');
    /* NOT IN CURRICULUM: Stage 4A approved existing OV7670 and LCD dependency chains; camera owns I2C1. */
    if (camera_init() != APP_OK || lcd1602_init() != APP_OK) { finish(); }
    for (;;) {
        session.reset = false;
        if (!preview_service(&session)) {
            camera_transport_cancel(&session.transport);
            response_line_reset(&session.line);
            if (session.input_error) { finish(); }
            /* Idle waiting for a connection/Reset release is not an active
             * transaction. Each iteration remains bounded; no retry/capture. */
            sleep_ms(1);
        } else {
            uint32_t now = time_us_32();
            /* Existing preview request/OCR budgets, not production deadlines. */
            uint32_t budget = session.transport.state == CAMERA_AWAITING_OCR ? 30000000u : 2000000u;
            if (camera_transport_timed_out(&session.transport,now,budget)) {
                preview_stop(); response_line_reset(&session.line);
            }
            /* NOT IN CURRICULUM: Stage 4A approved bounded USB input. */
            AppStatus line_status = response_line_feed(&session.line,getchar_timeout_us(1000));
            if (line_status != APP_NOT_READY) {
                if (line_status == APP_OK) {
                    if (session.transport.state == CAMERA_AWAITING_OCR && !sync_line(&session.line)) {
                        char text[33], first[17], second[17];
                        /* NOT IN CURRICULUM: Stage 4A approved shared existing OCR1/CRC parser. */
                        const char *error = camera_transport_reply(&session.transport,
                            session.line.data,session.line.size,text);
                        if (error == NULL) {
                            split_rows(text,first,second); display(first,second);
                        } else if (!wrong_frame_reply(error)) {
                            camera_transport_cancel(&session.transport);
                            preview_stop(); display(error,"");
                        }
                        /* A delayed wrong-ID/CRC reply is ignored within the
                         * existing total deadline, never displayed as text. */
                    } else {
                        (void)camera_transport_command(&session.transport,session.line.data,
                            session.line.size,now,true);
                    }
                }
                response_line_reset(&session.line);
            }
            if (session.transport.state == CAMERA_SENDING) {
                CameraFrame frame;
                uint32_t crc = 0;
                preview_stop();
                /* NOT IN CURRICULUM: Stage 4A approved existing camera_capture/get_frame; no vendor changes. */
                bool captured = preview_service(&session) && camera_capture() == APP_OK &&
                    preview_service(&session) && camera_get_frame(&frame) == APP_OK;
                AppStatus status = APP_ERROR;
                if (captured) {
                    /* NOT IN CURRICULUM: approved shared existing USB/CRC sender. */
                    status = camera_transport_send_frame(&frame,&crc,preview_service,&session);
                }
                /* NOT IN CURRICULUM: Stage 4A approved existing frame-release dependency. */
                camera_release_frame();
                preview_stop();
                if (status == APP_OK) {
                    camera_transport_await_reply(&session.transport,crc,time_us_32());
                } else {
                    camera_transport_cancel(&session.transport);
                    /* Sender is now quiescent and frame released. No normal
                     * trailer or USB diagnostics are emitted on this path. */
                    if (session.pending_sync && !session.reset && !session.input_error) {
                        (void)camera_transport_command(&session.transport,session.line.data,
                            session.line.size,time_us_32(),true);
                    }
                }
                session.pending_sync = false;
                response_line_reset(&session.line);
            }
        }
    }
}

int main(void) {
    stdio_init_all();
    /* NOT IN CURRICULUM: existing approved pump initialization/OFF path, standalone safety only. */
    AppStatus pump_status = pump_init();
    AppStatus uv_status = uv_led_init();
    preview_stop();
    if (pump_status != APP_OK || uv_status != APP_OK || buttons_init() != APP_OK) { finish(); }
    while (!stdio_usb_connected()) { sleep_ms(100); }
    sleep_ms(500);
    puts("Camera driver preview: native 320x240 RGB565; external pump power OFF.");
    puts("Capture implementation: drivers/camera/Camera.c; normal PCLK, scaler delay zero.");
    puts("Check module supply/logic, RESET HIGH, PWDN LOW, shared I2C pull-ups at 3.3V.");
    puts("Send c after checking wiring for scene, or t for internal color bars. One RGB565 frame. OCR1 supported.");
    int command;
    do { command = getchar_timeout_us(10000); } while (command != 'c' && command != 't' && command != 'C' && command != 'S');
    if (command == 'S') { run_sessions(); }
    CameraFrame frame;
    if (camera_capture() != APP_NOT_READY || camera_get_frame(NULL) != APP_ERROR ||
        camera_get_frame(&frame) != APP_NOT_READY || frame.data != NULL) {
        puts("ERROR camera API boundary check failed."); finish();
    }
    puts("Driver checks passed: capture before init and NULL/empty frame rejection.");
    if (camera_init() != APP_OK || camera_init() != APP_OK) {
        puts("ERROR camera driver initialization failed."); finish();
    }
    uint8_t request[1 + REQUEST_ID_SIZE];
    if (command == 'C') {
        // NOT IN CURRICULUM: Step 6 approved LCD init; camera already configured I2C1.
        if (lcd1602_init() != APP_OK) { printf("ERROR LCD initialization failed.\n"); finish(); }
        display("", "");
        unsigned size;
        const char *error = read_line(request, sizeof request, &size, 2000000u);
        if (error == NULL && (size != sizeof request || request[0] != ' ')) error = "Invalid request";
        for (unsigned i = 1; error == NULL && i < sizeof request; ++i) {
            uint8_t c = request[i];
            if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'))) error = "Invalid request";
        }
        if (error != NULL) { display(error, ""); printf("ERROR invalid request.\n"); finish(); }
    }
    if (command == 't' && camera_set_color_bars(true) != APP_OK) {
        puts("ERROR enabling internal color bars."); finish();
    }
    puts(command == 't' ? "MODE internal DSP bars; NOT a scene photo." : "MODE actual scene.");
    // Exercise repeated capture and explicit release with one allocation/init.
    for (unsigned attempt = 0; attempt < 2; ++attempt) {
        stdio_flush();
        AppStatus status = camera_capture();
        report();
        if (status != APP_OK || camera_get_frame(&frame) != APP_OK) {
            if (command == 'C') display("Capture failed", "");
            puts("ERROR camera driver capture failed; no image saved."); finish();
        }
        if (attempt == 0) {
            camera_release_frame();
            if (camera_get_frame(&frame) != APP_NOT_READY || frame.data != NULL) {
                puts("ERROR released frame remained accessible."); finish();
            }
        }
    }
    puts("Driver repeat-capture and release checks passed.");
    uint32_t frame_crc;
    /* NOT IN CURRICULUM: Stage 4A approved shared existing USB frame/CRC implementation. */
    AppStatus transfer_status = camera_transport_send_frame(&frame, &frame_crc, NULL, NULL);
    camera_release_frame();
    /* No USB diagnostics, trailer or OCR wait after an interrupted transfer.
     * This standalone preview terminates; resynchronization belongs to Part B. */
    if (transfer_status != APP_OK) { finish(); }
    if (command == 'C') receive_result(request + 1, frame_crc);
    camera_deinit();
    if (camera_get_frame(&frame) != APP_NOT_READY || frame.data != NULL) {
        puts("ERROR deinitialized frame remained accessible.");
    }
    puts("Driver test finished. Reconnect USB normally to repeat.");
    finish();
    return 0;
}
