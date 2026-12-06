#include "StateMachine.h"

#ifdef PICO_ON_DEVICE
#include <stdio.h>
#include "pico/stdlib.h"
#include "Buttons.h"
#include "Camera.h"
#include "LCD1602.h"
#include "OCR.h"
#include "Potentiometer.h"
#include "Pump.h"
#include "RC522.h"
#include "UV_LED.h"
#include "WaterLevel.h"

enum {
    EMPTY_LEVEL = 0,
    FULL_LEVEL = 1000,
    SUBMIT_TOLERANCE = 3,
    FAILURE_MESSAGE_US = 1500000,
    OCR_RETRY_US = 500000,
    RESET_DRAIN_PERCENT = 50,
    LEVEL_NOT_DISPLAYED = FULL_LEVEL + 1,
    RESET_TIMEOUT_US = 10000000
};
static bool capture_pending;

static AppStatus capture_and_display(bool *code_displayed) {
    char text[256] = {0};
    AppStatus status = APP_OK;
    if (!capture_pending) {
        status = camera_capture();
        capture_pending = status == APP_OK;
    }
    if (status == APP_OK) {
        status = ocr_read_text(text, sizeof text);
    }
    if (status == APP_NOT_READY && ocr_is_busy()) { return APP_OK; }
    capture_pending = false;
    camera_release_frame();
    text[sizeof text - 1] = '\0';
    if (status != APP_OK || !text[0]) {
        printf("Camera/OCR did not produce text (status %d)\n", status);
        return lcd1602_show_lines("Read failed", "Retrying...");
    }

    *code_displayed = true;
    printf("Code captured: %s\n", text);
    return lcd1602_show_lines("Code Captured:", text);
}

static int stop_with_error(const char *message) {
    pump_stop();
    uv_led_set(false);
    printf("%s\n", message);
    lcd1602_show_lines(message, "Restart system");
    ocr_cancel();
    capture_pending = false;
    camera_deinit();
    return 1;
}

static AppStatus poll_target(StateMachine *machine) {
    RfidUid uid;
    AppStatus status = rc522_poll(&uid);
    if (status == APP_NOT_READY) {
        return APP_OK;
    }

    /* Use the card's number on the calibrated 0..1000 scale, as in the demo. */
    uint16_t target;
    if (status != APP_OK || rc522_read_target_level(&uid, &target) != APP_OK ||
        target > FULL_LEVEL) {
        return lcd1602_show_lines("Invalid card", "Tap target card");
    }

    AppEvent event = {0};
    event.type = APP_EVENT_RFID_AUTHORIZED;
    event.target_level = target;
    state_machine_update(machine, &event);
    return APP_OK;
}

static AppStatus adjust_level(uint16_t level) {
    PumpCommand command;
    AppStatus status = potentiometer_command(&command);
    if (status != APP_OK) {
        return status;
    }
    if ((command.direction == PUMP_FILL && level >= FULL_LEVEL) ||
        (command.direction == PUMP_DRAIN && level <= EMPTY_LEVEL)) {
        command.direction = PUMP_STOP;
        command.speed_percent = 0;
    }
    return pump_apply(command);
}
#endif

int main(void) {
    StateMachine machine;
    state_machine_init(&machine);
#ifdef PICO_ON_DEVICE
    stdio_init_all();
    AppStatus pump_status = pump_init();
    AppStatus uv_status = uv_led_init();
    AppStatus camera_status = camera_init();
    if (lcd1602_init() != APP_OK) {
        printf("LCD initialization failed.\n");
        camera_deinit();
        return 1;
    }
    if (pump_status != APP_OK) { return stop_with_error("Pump init error"); }
    if (uv_status != APP_OK) { return stop_with_error("UV init error"); }
    if (camera_status != APP_OK) { return stop_with_error("Camera error"); }
    if (rc522_init() != APP_OK) { return stop_with_error("RFID init error"); }
    if (water_level_init() != APP_OK) { return stop_with_error("Level init error"); }
    if (potentiometer_init() != APP_OK) { return stop_with_error("Knob init error"); }
    if (buttons_init() != APP_OK) { return stop_with_error("Button error"); }
    if (ocr_init() != APP_OK) { return stop_with_error("OCR error"); }
    OCRConfig settings = {0};
    settings.single_line = true;
    if (ocr_configure(&settings) != APP_OK) { return stop_with_error("OCR error"); }

    if (lcd1602_show_lines("Tap target card", "") != APP_OK) {
        return stop_with_error("LCD error");
    }

    uint16_t displayed_level = LEVEL_NOT_DISPLAYED;
    bool code_displayed = false;
    uint32_t started_at = time_us_32();
    for (;;) {
        ButtonEvents buttons;
        if (buttons_poll_debounced(&buttons) != APP_OK) {
            return stop_with_error("Button error");
        }

        if (buttons.reset_pressed && machine.state != STATE_RESETTING) {
            pump_stop();
            ocr_cancel();
            capture_pending = false;
            camera_release_frame();
            if (uv_led_set(false) != APP_OK) { return stop_with_error("UV error"); }
            code_displayed = false;
            displayed_level = LEVEL_NOT_DISPLAYED;
            AppEvent event = {0};
            event.type = APP_EVENT_RESET;
            state_machine_update(&machine, &event);
            started_at = time_us_32();
            if (lcd1602_show_lines("Draining tank", "") != APP_OK) {
                return stop_with_error("LCD error");
            }
        } else if (buttons.submit_pressed && machine.state == STATE_BALANCING) {
            pump_stop();
            AppEvent event = {0};
            event.type = APP_EVENT_SUBMIT;
            state_machine_update(&machine, &event);
        }

        uint16_t level = 0;
        if (machine.state == STATE_BALANCING || machine.state == STATE_CHECKING ||
            machine.state == STATE_RESETTING) {
            if (water_level_read(&level) != APP_OK) {
                return stop_with_error("Level read error");
            }
        }

        switch (machine.state) {
            case STATE_WAITING_FOR_RFID:
                if (poll_target(&machine) != APP_OK) { return stop_with_error("LCD error"); }
                break;

            case STATE_FAILURE_RECOVERY:
                if ((uint32_t)(time_us_32() - started_at) >= FAILURE_MESSAGE_US) {
                    displayed_level = LEVEL_NOT_DISPLAYED;
                    machine.state = STATE_BALANCING;
                }
                break;

            case STATE_REWARD_SEQUENCE:
                if (!code_displayed &&
                    (capture_pending || (uint32_t)(time_us_32() - started_at) >= OCR_RETRY_US)) {
                    if (capture_and_display(&code_displayed) != APP_OK) {
                        return stop_with_error("LCD error");
                    }
                    started_at = time_us_32();
                }
                break;

            case STATE_BALANCING:
                if (adjust_level(level) != APP_OK) { return stop_with_error("Pump/knob error"); }
                if (level != displayed_level) {
                    if (lcd1602_show_levels(machine.target_level, level) != APP_OK) {
                        return stop_with_error("LCD error");
                    }
                    displayed_level = level;
                }
                break;

            case STATE_CHECKING: {
                char submitted[12] = "Level: ";
                uint16_t divisor = 1000;
                unsigned digit = 7;
                while (divisor > 1 && level < divisor) {
                    divisor = divisor / 10;
                }
                while (divisor > 0) {
                    submitted[digit] = (char)('0' + (level / divisor) % 10);
                    digit = digit + 1;
                    divisor = divisor / 10;
                }
                if (water_level_within_tolerance(level, machine.target_level, SUBMIT_TOLERANCE)) {
                    if (uv_led_set(true) != APP_OK) { return stop_with_error("UV error"); }
                    if (lcd1602_show_lines(submitted, "Reading code...") != APP_OK) {
                        return stop_with_error("LCD error");
                    }
                    machine.state = STATE_REWARD_SEQUENCE;
                    started_at = time_us_32();
                } else {
                    if (lcd1602_show_lines(submitted, "Failed. Retry") != APP_OK) {
                        return stop_with_error("LCD error");
                    }
                    machine.state = STATE_FAILURE_RECOVERY;
                    started_at = time_us_32();
                }
                break;
            }

            case STATE_RESETTING:
                if (level == EMPTY_LEVEL) {
                    pump_stop();
                    state_machine_init(&machine);
                    if (lcd1602_show_lines("Tap target card", "") != APP_OK) {
                        return stop_with_error("LCD error");
                    }
                } else if ((uint32_t)(time_us_32() - started_at) >= RESET_TIMEOUT_US) {
                    return stop_with_error("Drain timed out");
                } else if (pump_start_drain(RESET_DRAIN_PERCENT) != APP_OK) {
                    return stop_with_error("Drain error");
                }
                break;

            default:
                return stop_with_error("Game state error");
        }
    }
#else
    return (int)state_machine_state(&machine);
#endif
}
