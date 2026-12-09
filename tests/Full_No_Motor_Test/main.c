#include <stdio.h>
#include "pico/stdlib.h"
#include "Buttons.h"
#include "Camera.h"
#include "LCD1602.h"
#include "OCR.h"
#include "Potentiometer.h"
#include "RC522.h"
#include "UV_LED.h"
#include "WaterLevel.h"

static bool lcd_ready;

static void show(const char *title, const char *detail) {
    printf("%s | %s\n", title, detail);
    if (lcd_ready && lcd1602_show_lines(title, detail) != APP_OK) {
        lcd_ready = false;
        printf("LCD write failed; following readings are on USB.\n");
    }
}

/* Both ADC readings and all valid card targets fit in four digits. */
static void digits4(char *dest, uint16_t value) {
    for (int i = 3; i >= 0; --i) {
        dest[i] = (char)('0' + value % 10u);
        value = value / 10u;
    }
}

static void check_buttons(void) {
    show("Press both keys", "Submit and Reset");
    bool submit = false;
    bool reset = false;
    if (buttons_init() != APP_OK) {
        show("Buttons", "Init failed");
    } else {
        uint32_t start = time_us_32();
        while ((uint32_t)(time_us_32() - start) < 15000000u && !(submit && reset)) {
            ButtonEvents events;
            if (buttons_poll_debounced(&events) != APP_OK) {
                show("Buttons", "Read failed");
                break;
            }
            if (events.submit_pressed || events.reset_pressed) {
                submit = submit || events.submit_pressed;
                reset = reset || events.reset_pressed;
                show(submit ? "Submit seen" : "Press Submit",
                     reset ? "Reset seen" : "Press Reset");
            }
        }
        if (!(submit && reset)) {
            show(submit ? "Submit seen" : "Submit missing", reset ? "Reset seen" : "Reset missing");
        }
    }
    sleep_ms(2000);
}

static void check_analog(void) {
    show("Turn knob; vary", "water depth");
    sleep_ms(2000);
    bool knob_ready = potentiometer_init() == APP_OK;
    bool water_ready = water_level_init() == APP_OK;
    for (int sample = 0; sample < 30; ++sample) {
        char knob_line[] = "Knob: 0000%";
        char water_line[] = "Water: 0000/1000";
        uint8_t percent = 0;
        uint16_t level = 0;
        bool knob_ok = knob_ready && potentiometer_read_percent(&percent) == APP_OK;
        bool water_ok = water_ready && water_level_read(&level) == APP_OK;
        digits4(knob_line + 6, percent);
        digits4(water_line + 7, level);
        show(knob_ok ? knob_line : "Knob read error", water_ok ? water_line : "Water read error");
        sleep_ms(500);
    }
}

static void check_card(void) {
    show("RFID", "Tap target card");
    /* NOT IN CURRICULUM: rc522_init reuses the approved RFID SPI transport. */
    if (rc522_init() != APP_OK) {
        show("RFID", "Reader init fail");
        return;
    }
    uint32_t start = time_us_32();
    while ((uint32_t)(time_us_32() - start) < 15000000u) {
        RfidUid uid;
        /* NOT IN CURRICULUM: rc522_poll reuses the approved card selection. */
        AppStatus status = rc522_poll(&uid);
        if (status == APP_OK) {
            uint16_t target;
            /* NOT IN CURRICULUM: rc522_read_target_level uses the existing approved card read. */
            if (rc522_read_target_level(&uid, &target) == APP_OK) {
                char line[] = "Target: 0000";
                digits4(line + 8, target);
                show("Card read", line);
            } else {
                show("Card detected", "Target unreadable");
            }
            return;
        }
        if (status != APP_NOT_READY) {
            show("RFID", "Reader error");
            return;
        }
        sleep_ms(100);
    }
    show("RFID", "No card seen");
}

static void check_uv(void) {
    if (uv_led_init() != APP_OK) {
        show("UV LED", "Init failed");
        return;
    }
    show("UV LED pulse", "Watch target");
    sleep_ms(1500);
    AppStatus on = uv_led_set(true);
    sleep_ms(1000);
    AppStatus off = uv_led_set(false);
    show("UV LED", on == APP_OK && off == APP_OK ? "Pulse finished" : "Control error");
}

static void check_camera(void) {
    show("Aim at one line", "of printed text");
    sleep_ms(3000);
    if (camera_init() != APP_OK) {
        show("Camera", "Init failed");
        return;
    }
    OCRConfig config = {0};
    config.single_line = true;
    if (camera_capture() != APP_OK) {
        show("Camera", "Capture failed");
    } else if (ocr_init() != APP_OK || ocr_configure(&config) != APP_OK) {
        show("Frame captured", "OCR init failed");
    } else {
        char text[256] = {0};
        AppStatus status = ocr_read_text(text, sizeof text);
        text[sizeof text - 1] = '\0';
        show("Frame captured", status == APP_OK && text[0] ? text : "No text read");
    }
    camera_release_frame();
    camera_deinit();
}

int main(void) {
    stdio_init_all();
    for (;;) {
        lcd_ready = lcd1602_init() == APP_OK;
        if (!lcd_ready) { printf("LCD initialization failed.\n"); }
        show("Full board test", "Motor excluded");
        sleep_ms(2000);
        check_buttons();
        check_analog();
        check_card();
        sleep_ms(2500);
        check_uv();
        sleep_ms(1500);
        check_camera();
        sleep_ms(5000);
    }
}
