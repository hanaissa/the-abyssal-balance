#include "StateMachine.h"
#include "AppConfig.h"
#include "WaterLevel.h"
#include "RC522.h"
#include "Potentiometer.h"
#include "Buttons.h"
#include "LCD1602.h"
#include "Pump.h"
#include "UV_LED.h"
#include <stddef.h>
#include <stdio.h>
#ifdef PICO_ON_DEVICE
#include "pico/stdlib.h"
/* NOT IN CURRICULUM: Stage 4A approved existing production USB stdio dependency. */
#include "pico/stdio_usb.h"
#ifndef ABYSSAL_COORDINATOR_TEST
#include "hardware/gpio.h"
#include "hardware/pwm.h"
#include "hardware/structs/io_bank0.h"
#endif
#endif

/* Failed Submit: drain at this speed until the sensor reads empty or the
 * time limit passes, whichever comes first; then return to balancing. */
enum {
    FAILED_DRAIN_PERCENT = 100,
    FAILED_DRAIN_MAX_US = 5000000
};

/* Calibrated level bounds and existing pump settings. */
enum {
    EMPTY_LEVEL = 0,
    FULL_LEVEL = 1000,
    /* Levels are a straight line between calibration marks, so sensor noise
     * makes a dry sensor read a few units above 0 and a fully wet one a few
     * below 1000. Pump limits use these margins so they always trigger. */
    EMPTY_STOP_LEVEL = 10,
    FULL_STOP_LEVEL = 990,
    /* 50% barely moved water on 2026-12-13 (601 -> 583 in 6.8 s). */
    RESET_DRAIN_PERCENT = 100,
    /* All timing values below are microseconds; keep measured tuning unchanged. */
    RESET_TIMEOUT_US = 10000000,
    REWARD_LAPTOP_WAIT_US = 15000000,
    REWARD_HANDSHAKE_US = 2000000,
    REWARD_TRANSFER_US = 5000000,
    REWARD_OCR_US = 15000000,
    UV_SETTLING_US = 100000,
    UV_REWARD_TIMEOUT_US = 15000000,
    /* Delay before a failed camera/OCR read is retried (model rewardRetryDelay). */
    READ_RETRY_US = 500000,
    /* Submit check. Measured 2026-12-13: after the pumps stop, the reading
     * keeps rising for about 3 s (e.g. 629, 653, 658, 660 at 0.2/1.2/2.2/3.2 s)
     * and then holds within +/-1 raw count. So wait CHECK_SETTLE_US, then
     * read every CHECK_SAMPLE_INTERVAL_US and judge as soon as the last
     * CHECK_WINDOW levels agree within CHECK_MAX_LEVEL_RANGE units. If they
     * never agree before CHECK_TIMEOUT_US, show "Reading unstable". */
    CHECK_SETTLE_US = 2000000,
    CHECK_SAMPLE_INTERVAL_US = 500000,
    CHECK_TIMEOUT_US = 8000000,
    CHECK_RETRY_MESSAGE_US = 1000000,
    CHECK_WINDOW = 3,
    CHECK_MAX_LEVEL_RANGE = 8
};

#ifndef ABYSSAL_COORDINATOR_TEST
int main(void) {
    StateMachine machine;
    state_machine_init(&machine);
    state_machine_start(&machine);

    while (true) {
        state_machine_poll(&machine);
    }
}
#endif

static AppStatus show_message(StateMachine *machine, const char *first, const char *second) {
    if (!machine->lcd_ready) { return APP_NOT_READY; }
    /* NOT IN CURRICULUM: Stage 2 approved LCD rows, timeout and timing dependencies. */
    AppStatus status = lcd1602_show_lines(first, second);
    machine->message_valid = status == APP_OK;
    if (status != APP_OK) { machine->lcd_ready = false; }
    if (status == APP_OK) { machine->message_state = machine->state; }
    return status;
}

/* "Level: 752" from the submitted calibrated 0..1000 snapshot. */
static void format_submitted_level(char out[17], uint16_t level) {
    const char prefix[] = "Level: ";
    unsigned n = 0;
    while (prefix[n] != '\0') { out[n] = prefix[n]; ++n; }
    if (level > FULL_LEVEL) { level = FULL_LEVEL; }
    uint16_t divisor = 1000;
    while (divisor > 1 && level < divisor) { divisor = divisor / 10; }
    while (divisor > 0) {
        out[n] = (char)('0' + (level / divisor) % 10);
        ++n;
        divisor = divisor / 10;
    }
    out[n] = '\0';
}

static unsigned text_length(const char *text, unsigned limit) {
    unsigned n = 0;
    while (n < limit && text[n] != '\0') { ++n; }
    return n;
}

#ifdef PICO_ON_DEVICE
/* Confirm a reversal on the next valid sample. Expire an old candidate. */
static uint16_t lcd_current_level(StateMachine *machine, uint16_t level, uint32_t now) {
    if (!machine->lcd_level_valid) {
        machine->lcd_level_valid = true;
        machine->lcd_level = level;
        machine->lcd_direction = machine->lcd_pending_direction = 0;
        return level;
    }
    if (level == machine->lcd_level) {
        machine->lcd_pending_direction = 0;
        return level;
    }
    int direction = level > machine->lcd_level ? 1 : -1;
    if (direction != machine->lcd_direction &&
        (direction != machine->lcd_pending_direction || now - machine->lcd_pending_at > 1500000u ||
         (direction > 0 ? level < machine->lcd_pending_level : level > machine->lcd_pending_level))) {
        machine->lcd_pending_direction = direction;
        machine->lcd_pending_level = level;
        machine->lcd_pending_at = now;
        return machine->lcd_level;
    }
    machine->lcd_pending_direction = 0;
    machine->lcd_direction = direction;
    machine->lcd_level = level;
    return level;
}
#endif

/* State changes replace messages; ordinary balancing refreshes do not.
 * No blocking sleep is introduced; timed exits are polled. */
static AppStatus show_state_message(StateMachine *machine) {
    if (machine->message_valid && machine->message_state == machine->state) {
        return APP_OK;
    }
    char level_row[17];
    switch (machine->state) {
        case STATE_WAITING_FOR_RFID:
            return show_message(machine, "Tap target card", "");
        case STATE_RESETTING:
            return show_message(machine, "Resetting...", "");
        case STATE_CHECKING:
            if (!machine->check_retry) { return show_message(machine, "Checking...", ""); }
            return show_message(machine, "Reading unstable", "Try again");
        case STATE_REWARD_SEQUENCE:
            /* Project 3: the water level reading is displayed once Submit is pressed. */
            format_submitted_level(level_row, machine->current_level);
            return show_message(machine, level_row, "Reading code...");
        case STATE_FAILURE_RECOVERY:
            format_submitted_level(level_row, machine->current_level);
            return show_message(machine, level_row, "Failed. Draining");
        case STATE_READ_FAILED:
            return show_message(machine, "Read failed", "Retrying...");
        case STATE_TEXT_DISPLAYED: {
            /* Project 3: "Code Captured: <text>". Codes longer than one row
             * keep the two-row layout so no characters are lost. */
            if (text_length(machine->recognized_text, 17) <= 16) {
                return show_message(machine, "Code Captured:", machine->recognized_text);
            }
            /* Row selection is application policy; the LCD driver formats,
             * pads and replaces both rows. Session text is zero-filled. */
            char first[17];
            for (unsigned i = 0; i < 16; ++i) { first[i] = machine->recognized_text[i]; }
            first[16] = '\0';
            return show_message(machine, first, machine->recognized_text + 16);
        }
        default:
            return APP_OK;
    }
}

static void application_fault(StateMachine *machine, const char *message) {
    AppEvent fault = {APP_EVENT_ERROR, 0, NULL, 0, false, true, false, 0};
    state_machine_update(machine, &fault);
    /* Shutdown precedes error reporting, even if the LCD is broken. */
    (void)state_machine_stop_outputs(machine);
    if (machine->lcd_ready && show_message(machine, message, "") != APP_OK) {
        machine->lcd_ready = false;
    }
}

/* Safe outputs first. The LCD owns I2C1; camera capture is on the laptop. */
void state_machine_start(StateMachine *machine) {
    if (machine == NULL || machine->started || machine->state != STATE_WAITING_FOR_RFID ||
        machine->target_valid) { return; }
    /* NOT IN CURRICULUM: Stage 2 approved pump_init's existing safe PWM initialization. */
    AppStatus pump_status = pump_init();
    if (uv_led_init() == APP_OK) { machine->uv_ready = true; }
    AppStatus stop_status = state_machine_stop_outputs(machine);
    if (pump_status != APP_OK || !machine->uv_ready || stop_status != APP_OK) {
        application_fault(machine, "Output init err");
        return;
    }
    if (state_machine_set_tolerance(machine, WATER_LEVEL_TOLERANCE) != APP_OK ||
        state_machine_set_reward_budgets(machine, REWARD_HANDSHAKE_US,
            REWARD_TRANSFER_US, REWARD_OCR_US) != APP_OK) {
        state_machine_enter_fault(machine);
        return;
    }
    if (buttons_init() != APP_OK || water_level_init() != APP_OK ||
        potentiometer_init() != APP_OK) {
        application_fault(machine, "Input init error");
        return;
    }
#ifdef PICO_ON_DEVICE
    stdio_init_all();
#endif
    /* NOT IN CURRICULUM: Stage 2 approved RC522/SPI/library call chain. */
    AppStatus rfid_status = rc522_init();
    if (lcd1602_init() != APP_OK) {
        application_fault(machine, "LCD init error");
        return;
    }
    machine->lcd_ready = true;
    if (rfid_status != APP_OK) {
        application_fault(machine, "RFID init error");
        return;
    }
    machine->started = true;
    if (show_message(machine, "Tap target card", "") != APP_OK) {
        application_fault(machine, "LCD write error");
    }
}

/* Check raw Reset before/after blocking driver calls. Holding it cannot
 * trigger gameplay or repeated recovery transitions. Faults remain latched. */
static bool reset_requested(StateMachine *machine, bool debounced_reset) {
    ButtonEvents buttons = {false, false};
    if (buttons_poll(&buttons) != APP_OK) {
        application_fault(machine, "Button error");
        return true;
    }
    if (!buttons.reset_pressed && !debounced_reset) {
        machine->reset_held = false;
        return false;
    }
    if (!machine->reset_held) {
        machine->reset_held = true;
        AppEvent reset = {APP_EVENT_RESET, 0, NULL, 0, true, false, false, 0};
        state_machine_update(machine, &reset);
        if (state_machine_stop_outputs(machine) != APP_OK) {
            application_fault(machine, "Output stop err");
        } else if (show_state_message(machine) != APP_OK) {
            application_fault(machine, "LCD write error");
        }
    }
    return true;
}

static void read_card(StateMachine *machine) {
    RfidUid uid = {0};
    /* NOT IN CURRICULUM: Stage 2 approved RC522/SPI/library call chain. */
    AppStatus status = rc522_poll(&uid);
    bool reset_pending = reset_requested(machine, false);
    if (status != APP_OK && status != APP_NOT_READY) {
        printf("RFID diagnostic: card detection/selection failed, status=%d\n", (int)status);
        application_fault(machine, rc522_scan_error()); return;
    }
    if (reset_pending || status == APP_NOT_READY) { return; }
    printf("RFID diagnostic: selected UID");
    for (unsigned i = 0; i < uid.length; ++i) {
        printf(" %02X", (unsigned)uid.uid[i]);
    }
    printf("; reading stored target\n");
    uint16_t target = 0;
    /* NOT IN CURRICULUM: Stage 2 approved read-only RC522 card-memory transaction. */
    status = rc522_read_target_level(&uid, &target);
    reset_pending = reset_requested(machine, false);
    if (status == APP_ERROR) {
        printf("RFID diagnostic: block 4 target read failed, status=%d\n", (int)status);
        application_fault(machine, "RFID data error"); return;
    }
    printf("RFID diagnostic: target status=%d value=%u\n", (int)status, (unsigned)target);
    if (reset_pending) { return; }
    if (status != APP_OK || target > 1000u) {
        if (show_message(machine, "Invalid card", "Tap target card") != APP_OK) {
            application_fault(machine, "LCD write error");
        }
        return;
    }
    AppEvent card = {APP_EVENT_RFID_AUTHORIZED, target, NULL, 0, false, false, false, 0};
    state_machine_update(machine, &card);
}

static void begin_submit(StateMachine *machine) {
    if (state_machine_stop_outputs(machine) != APP_OK) {
        application_fault(machine, "Output stop err");
        return;
    }
    if (!machine->tolerance_configured) {
        printf("Submission skipped: submission tolerance is not configured.\n");
        return;
    }
    AppEvent event = {APP_EVENT_SUBMIT, 0, NULL, 0, false, false, false, 0};
    event.session_id = machine->session_id;
    event.sensor_valid = machine->sensor_valid;
    event.current_level = machine->current_level;
    state_machine_update(machine, &event);
    if (machine->state != STATE_CHECKING) { return; }
    machine->sensor_valid = false;
    machine->check_samples = 0;
    machine->check_retry = false;
#ifdef PICO_ON_DEVICE
    machine->check_started_at = time_us_32();
#endif
    if (show_state_message(machine) != APP_OK) {
        application_fault(machine, "LCD write error");
    }
}

/* Called from bounded driver work, never from an interrupt. No display calls:
 * an interrupted LCD byte must finish before another message is written. */
static bool service_controls(void *context) {
    StateMachine *machine = context;
    if (machine->controls_interrupted) { return false; }
    ButtonEvents buttons = {false, false};
    if (buttons_poll(&buttons) != APP_OK) {
        state_machine_enter_fault(machine);
        machine->controls_interrupted = true;
        return false;
    }
    machine->submit_down = buttons.submit_pressed;
    if (buttons.reset_pressed) {
        machine->reset_held = true;
        AppEvent reset = {APP_EVENT_RESET, 0, NULL, 0, true, false, false, 0};
        state_machine_update(machine, &reset);
        machine->controls_interrupted = true;
        return false;
    }
    if (buttons.submit_pressed && machine->state == STATE_BALANCING && state_machine_stop_outputs(machine) != APP_OK) {
        state_machine_enter_fault(machine);
        machine->controls_interrupted = true;
        return false;
    }
    return true;
}

/* Report cancellation only after the driver has returned, avoiding recursive
 * LCD access. Ordinary driver errors use the existing fault path instead. */
static bool finish_interruption(StateMachine *machine) {
    if (!machine->controls_interrupted) { return false; }
    if (machine->state == STATE_FAULT) {
        application_fault(machine, "Button error");
    } else if (show_state_message(machine) != APP_OK) {
        application_fault(machine, "LCD write error");
    }
    return true;
}

#ifdef PICO_ON_DEVICE
/* No settled reading before CHECK_TIMEOUT_US: show "Reading unstable". */
static void check_unstable(StateMachine *machine, uint32_t now, uint32_t elapsed) {
    printf("CHECK unstable after %u samples, %lums\n", machine->check_samples,
           (unsigned long)(elapsed / 1000u));
    machine->check_retry = true;
    machine->check_started_at = now;
    machine->message_valid = false;
    if (show_state_message(machine) != APP_OK) { application_fault(machine, "LCD write error"); }
}

static void poll_submit(StateMachine *machine) {
    uint32_t now = time_us_32();
    uint32_t elapsed = now - machine->check_started_at;
    AppEvent result = {APP_EVENT_CHECK_UNSTABLE, 0, NULL, machine->session_id, false, false, false, 0};
    if (machine->check_retry) {
        if (elapsed >= CHECK_RETRY_MESSAGE_US) { state_machine_update(machine, &result); }
        return;
    }
    if (elapsed >= CHECK_TIMEOUT_US) { check_unstable(machine, now, elapsed); return; }
    /* Keep reading at the normal rate (one new reading per
     * WATER_SENSOR_READ_INTERVAL_MS) even while waiting: measured 2026-12-13,
     * a 2 s pause let the sensor recover and read ~100 counts high
     * (LCD 754 before Submit, check 841..815 on the same still water). */
    uint16_t level, raw;
    AppStatus status = water_level_read_serviced(&level, service_controls, machine);
    if (finish_interruption(machine)) { return; }
    if (!service_controls(machine)) { (void)finish_interruption(machine); return; }
    if (status != APP_OK || level > FULL_LEVEL || water_level_get_last_raw(&raw) != APP_OK) {
        application_fault(machine, "Sensor error");
        return;
    }
    now = time_us_32();
    elapsed = now - machine->check_started_at;
    if (elapsed < CHECK_SETTLE_US) { return; }
    if (elapsed < CHECK_TIMEOUT_US &&
        (machine->check_samples == 0 || now - machine->check_last_sample_at >= CHECK_SAMPLE_INTERVAL_US)) {
        machine->check_last_sample_at = now;
        machine->check_levels[machine->check_samples % CHECK_WINDOW] = level;
        ++machine->check_samples;
        /* Diagnostic only; the laptop OCR script ignores unknown lines. */
        printf("CHECK sample=%u t=%lums raw=%u level=%u\n", machine->check_samples,
               (unsigned long)(elapsed / 1000u), (unsigned)raw, (unsigned)level);
        if (machine->check_samples >= CHECK_WINDOW && elapsed < CHECK_TIMEOUT_US) {
            uint16_t low = machine->check_levels[0], high = machine->check_levels[0];
            for (unsigned i = 1; i < CHECK_WINDOW; ++i) {
                if (machine->check_levels[i] < low) { low = machine->check_levels[i]; }
                if (machine->check_levels[i] > high) { high = machine->check_levels[i]; }
            }
            if (high - low <= CHECK_MAX_LEVEL_RANGE) {
                printf("CHECK settled: last %u levels %u..%u, judged level=%u target=%u\n",
                       (unsigned)CHECK_WINDOW, (unsigned)low, (unsigned)high,
                       (unsigned)level, (unsigned)machine->target_level);
                machine->current_level = level;
                machine->sensor_valid = true;
                result.type = water_level_within_tolerance(level, machine->target_level,
                    machine->submission_tolerance) ? APP_EVENT_CHECK_PASSED : APP_EVENT_CHECK_FAILED;
                state_machine_update(machine, &result);
                if (show_state_message(machine) != APP_OK) { application_fault(machine, "LCD write error"); }
                return;
            }
        }
    }
    if (elapsed >= CHECK_TIMEOUT_US) { check_unstable(machine, now, elapsed); }
}
#endif

static void reward_read_failed(StateMachine *machine) {
    AppEvent failed = {APP_EVENT_READ_FAILED,0,NULL,machine->session_id,false,false,false,0};
    state_machine_update(machine,&failed);
    if (machine->state == STATE_READ_FAILED && show_state_message(machine) != APP_OK) {
        application_fault(machine,"LCD write error");
    }
}
#ifdef PICO_ON_DEVICE
static bool reward_uv_timed_out(const StateMachine *machine) {
    return machine->reward_uv_on &&
        (uint32_t)(time_us_32() - machine->uv_on_since) >= UV_REWARD_TIMEOUT_US;
}

#endif
static void reward_poll(StateMachine *machine) {
    if (!machine->target_valid || !machine->level_validated) {
        application_fault(machine,"Reward not valid"); return;
    }
    if (!machine->reward_configured) { return; }
#ifdef PICO_ON_DEVICE
    uint32_t now = time_us_32();
    if (!machine->reward_wait_started) {
        machine->reward_wait_started = true;
        machine->reward_wait_since = now;
    }
    if (reward_uv_timed_out(machine) ||
        (machine->transport.state == CAMERA_UNSYNCHRONIZED &&
         (uint32_t)(now - machine->reward_wait_since) >= REWARD_LAPTOP_WAIT_US)) {
        reward_read_failed(machine);
        return;
    }
    /* NOT IN CURRICULUM: Stage 4A approved existing USB connection check. */
    if (!stdio_usb_connected()) {
        if (machine->transport.state != CAMERA_UNSYNCHRONIZED) { reward_read_failed(machine); }
        return;
    }
    if (!machine->reward_announced) {
        printf("REWARD1\n");
        machine->reward_announced = true;
    }
    if (machine->transport.state != CAMERA_SENDING && camera_transport_timed_out(&machine->transport,
        now,machine->transport.state == CAMERA_AWAITING_OCR ? machine->ocr_budget : machine->handshake_budget)) {
        reward_read_failed(machine); return;
    }
    if (machine->transport.state != CAMERA_SENDING) {
        for (unsigned i = 0; i < RESPONSE_CAPACITY; ++i) {
            /* NOT IN CURRICULUM: Stage 4A approved zero-wait USB byte input. */
            int byte = getchar_timeout_us(0);
            if (byte < 0) { break; }
            AppStatus status = response_line_feed(&machine->reply_line,byte);
            if (status != APP_NOT_READY) {
                if (status == APP_OK && machine->transport.state == CAMERA_AWAITING_OCR &&
                    machine->reply_line.size >= 5 && machine->reply_line.data[0] == 'O') {
                    char text[33];
                    /* NOT IN CURRICULUM: Stage 4A approved shared OCR1 parser/CRC validation. */
                    const char *error = camera_transport_reply(&machine->transport,
                        machine->reply_line.data,machine->reply_line.size,text);
                    if (error != NULL) { reward_read_failed(machine); return; }
                    AppEvent ocr = {APP_EVENT_OCR_READY,0,text,machine->session_id,false,false,false,0};
                    state_machine_update(machine,&ocr);
                    response_line_reset(&machine->reply_line);
                    if (show_state_message(machine) != APP_OK) {
                        application_fault(machine,"LCD write error");
                    } else if (machine->state == STATE_TEXT_DISPLAYED &&
                               state_machine_stop_outputs(machine) != APP_OK) {
                        application_fault(machine,"Output stop err");
                    }
                    return;
                }
                if (status == APP_OK) {
                    /* Acknowledgments only here, outside capture/sender calls. */
                    (void)camera_transport_command(&machine->transport,machine->reply_line.data,
                        machine->reply_line.size,now,true);
                }
                response_line_reset(&machine->reply_line);
                break;
            }
        }
    }
    if (machine->transport.state != CAMERA_SENDING) { return; }
    if (!machine->reward_uv_on) {
        if (uv_led_set(true) != APP_OK) { application_fault(machine,"UV error"); return; }
        machine->reward_uv_on = true;
        machine->uv_on_since = time_us_32();
        machine->capture_ready = false;
        return;
    }
    /* Unsigned elapsed polling also handles timer wrap. Reset is checked by
     * the coordinator on every iteration; no blocking settling sleep. */
    if (!machine->capture_ready &&
        (uint32_t)(time_us_32()-machine->uv_on_since) >= UV_SETTLING_US) {
        (void)state_machine_reward_ready(machine,machine->session_id);
    }
    if (!machine->capture_ready) { return; }
    if (!service_controls(machine)) { (void)finish_interruption(machine); return; }
    /* The laptop captures its USB webcam only after this fresh request.
     * Preserve UV settling, session validation, cancellation and OCR deadlines. */
    machine->capture_ready = false;
    uint32_t sent_at = time_us_32();
    AppStatus send_status = camera_transport_request_webcam(&machine->transport, sent_at);
    if (!service_controls(machine)) { (void)finish_interruption(machine); return; }
    if (finish_interruption(machine) || machine->state != STATE_REWARD_SEQUENCE) { return; }
    if (send_status != APP_OK || !stdio_usb_connected() || reward_uv_timed_out(machine) ||
        (uint32_t)(time_us_32() - sent_at) >= machine->transfer_budget) {
        reward_read_failed(machine);
        return;
    }
    machine->transport.since = time_us_32();
#else
    reward_read_failed(machine);
#endif
}

#ifdef PICO_ON_DEVICE
/* Service the cutoff and Reset during each bounded sampling interval. */
static bool service_reset_drain(void *context) {
    StateMachine *machine = context;
    if ((uint32_t)(time_us_32() - machine->reset_started_at) >= RESET_TIMEOUT_US) {
        pump_stop();
        return false;
    }
    return service_controls(machine);
}

/* Diagnostic only: drain readings over USB, about four per second. */
static void trace_drain(const char *name, uint32_t started_at, uint16_t level) {
    static uint32_t last_print;
    uint32_t now = time_us_32();
    if ((uint32_t)(now - last_print) < 250000u) { return; }
    last_print = now;
    uint16_t raw = 0;
    (void)water_level_get_last_raw(&raw);
    printf("%s t=%lums raw=%u level=%u\n", name,
           (unsigned long)((uint32_t)(now - started_at) / 1000u), (unsigned)raw, (unsigned)level);
}

static void poll_reset_drain(StateMachine *machine) {
    if (!machine->reset_timer_started) {
        machine->reset_started_at = time_us_32();
        machine->reset_timer_started = true;
    }
    if ((uint32_t)(time_us_32() - machine->reset_started_at) >= RESET_TIMEOUT_US) {
        uint16_t raw = 0;
        (void)water_level_get_last_raw(&raw);
        printf("RESET drain timeout after %lums, last raw=%u (empty needs level <= %u)\n",
               (unsigned long)(RESET_TIMEOUT_US / 1000u), (unsigned)raw, (unsigned)EMPTY_STOP_LEVEL);
        application_fault(machine, "Drain timeout");
        return;
    }
    if (reset_requested(machine, false)) { pump_stop(); return; }
    if (show_state_message(machine) != APP_OK) {
        application_fault(machine, "LCD write error");
        return;
    }
    uint16_t level = 0;
    AppStatus status = water_level_read_serviced(&level, service_reset_drain, machine);
    if (finish_interruption(machine)) { return; }
    if ((uint32_t)(time_us_32() - machine->reset_started_at) >= RESET_TIMEOUT_US) {
        application_fault(machine, "Drain timeout");
        return;
    }
    if (status != APP_OK || level > FULL_LEVEL) {
        application_fault(machine, "Drain sensor err");
        return;
    }
    trace_drain("RESET", machine->reset_started_at, level);
    if (reset_requested(machine, false)) { pump_stop(); return; }
    if (level <= EMPTY_STOP_LEVEL) {
        printf("RESET empty reached, level=%u\n", (unsigned)level);
        AppEvent complete = {APP_EVENT_RESET_COMPLETE,0,NULL,0,false,false,false,0};
        state_machine_update(machine, &complete);
        if (machine->state == STATE_FAULT) { application_fault(machine, "Output stop err"); return; }
        if (show_state_message(machine) != APP_OK) { application_fault(machine, "LCD write error"); }
        return;
    }
    PumpCommand drain = {PUMP_DRAIN, RESET_DRAIN_PERCENT};
    /* NOT IN CURRICULUM: owner approved existing pump_apply/L298N PWM for bounded Reset draining. */
    if (pump_apply(drain) != APP_OK) { application_fault(machine, "Drain pump error"); }
}

static bool penalty_elapsed(const StateMachine *machine) {
    return (uint32_t)(time_us_32() - machine->penalty_started_at) >= FAILED_DRAIN_MAX_US;
}

/* Stop the failed-Submit drain the moment its time ends, even mid-sample. */
static bool service_penalty_drain(void *context) {
    StateMachine *machine = context;
    if (penalty_elapsed(machine)) {
        pump_stop();
        return false;
    }
    return service_controls(machine);
}

static void finish_penalty(StateMachine *machine) {
    AppEvent done = {APP_EVENT_PENALTY_COMPLETE,0,NULL,machine->session_id,false,false,false,0};
    state_machine_update(machine, &done);
    if (machine->state == STATE_FAULT) { application_fault(machine, "Output stop err"); }
}

/* Failed Submit: show "Failed. Draining", drain at FAILED_DRAIN_PERCENT until
 * the sensor reads empty or FAILED_DRAIN_MAX_US passes, then stop the pump and
 * return to BALANCING on the same card. Every poll is bounded by that time
 * limit. Reset, sensor and pump errors keep their existing priority. */
static void poll_failure_penalty(StateMachine *machine) {
    if (!machine->penalty_timer_started) {
        machine->penalty_started_at = time_us_32();
        machine->penalty_timer_started = true;
    }
    if (reset_requested(machine, false)) { pump_stop(); return; }
    if (show_state_message(machine) != APP_OK) {
        application_fault(machine, "LCD write error");
        return;
    }
    if (penalty_elapsed(machine)) { finish_penalty(machine); return; }
    uint16_t level = 0;
    AppStatus status = water_level_read_serviced(&level, service_penalty_drain, machine);
    if (finish_interruption(machine)) { return; }
    if (penalty_elapsed(machine)) { finish_penalty(machine); return; }
    if (status != APP_OK || level > FULL_LEVEL) {
        application_fault(machine, "Sensor error");
        return;
    }
    trace_drain("FAILDRAIN", machine->penalty_started_at, level);
    if (reset_requested(machine, false)) { pump_stop(); return; }
    if (level <= EMPTY_STOP_LEVEL) {
        /* Sensor reads empty: stop now instead of running the pump dry. */
        finish_penalty(machine);
        return;
    }
    PumpCommand drain = {PUMP_DRAIN, FAILED_DRAIN_PERCENT};
    /* NOT IN CURRICULUM: same approved pump_apply/L298N PWM path as Reset draining. */
    if (pump_apply(drain) != APP_OK) { application_fault(machine, "Drain pump error"); }
}

/* Project 3 reward: retry a failed camera/OCR read after READ_RETRY_US.
 * The retry announces REWARD1 again, so the laptop's --game mode repeats
 * automatically. Outputs stay OFF while waiting. */
static void poll_read_retry(StateMachine *machine) {
    if (!machine->retry_timer_started) {
        machine->read_failed_at = time_us_32();
        machine->retry_timer_started = true;
        return;
    }
    if ((uint32_t)(time_us_32() - machine->read_failed_at) < READ_RETRY_US) { return; }
    AppEvent retry = {APP_EVENT_READ_RETRY,0,NULL,machine->session_id,false,false,false,0};
    state_machine_update(machine, &retry);
    if (machine->state == STATE_FAULT) { application_fault(machine, "Output stop err"); return; }
    if (show_state_message(machine) != APP_OK) { application_fault(machine, "LCD write error"); }
}
#endif

void state_machine_poll(StateMachine *machine) {
    if (machine == NULL) { return; }
    machine->controls_interrupted = false;
    /* Drain states service their own Reset, sensor and timeout protections. */
    switch (machine->state) {
#ifdef PICO_ON_DEVICE
        case STATE_RESETTING:
            if (machine->started) { poll_reset_drain(machine); return; }
            break;
        case STATE_FAILURE_RECOVERY:
            if (machine->started) { poll_failure_penalty(machine); return; }
            break;
#endif
        default:
            break;
    }
    /* Common output interlocks and input validation precede gameplay work. */
    if (machine->state != STATE_BALANCING && machine->state != STATE_REWARD_SEQUENCE &&
        state_machine_stop_outputs(machine) != APP_OK) {
        application_fault(machine, "Output stop err"); return;
    }
    if (machine->state == STATE_FAULT) { return; }
    if (!machine->started) { application_fault(machine, "Not initialized"); return; }
    if (machine->state == STATE_BALANCING &&
        (!machine->target_valid || machine->target_level > 1000u)) {
        application_fault(machine, "Target error"); return;
    }
    if (machine->state == STATE_BALANCING && !water_level_is_calibrated()) {
        application_fault(machine, "Sensor error"); return;
    }
    if (machine->state == STATE_BALANCING && !machine->sensor_valid &&
        state_machine_stop_outputs(machine) != APP_OK) { application_fault(machine, "Output stop err"); return; }
#ifdef PICO_ON_DEVICE
    /* Keep the sensor's steady read rhythm (one reading per
     * WATER_SENSOR_READ_INTERVAL_MS) in states that do not use the level
     * (after the output interlocks above have stopped the pumps):
     * after a pause the sensor reads high and then sinks for tens of seconds
     * (measured 2026-12-13), which would skew the next round's readings. */
    if (machine->started && (machine->state == STATE_WAITING_FOR_RFID ||
        machine->state == STATE_READ_FAILED || machine->state == STATE_TEXT_DISPLAYED)) {
        uint16_t ignored = 0;
        (void)water_level_read(&ignored);
    }
#endif
    switch (machine->state) {
    case STATE_REWARD_SEQUENCE:
        /* NOT IN CURRICULUM: approved pump_stop OFF-only path during reward. */
        pump_stop();
        {   /* Same steady sensor read rhythm as above, after the pumps stop. */
            uint16_t ignored = 0;
            (void)water_level_read(&ignored);
        }
        if (reset_requested(machine, false)) { return; }
        if (show_state_message(machine) != APP_OK) { application_fault(machine, "LCD write error"); return; }
        reward_poll(machine);
        return;
    default:
        break;
    }
    if (reset_requested(machine, false)) { return; }
    if (!service_controls(machine)) { (void)finish_interruption(machine); return; }
    ButtonEvents buttons = {false, false};
    AppStatus button_status = buttons_poll_debounced_serviced(&buttons, service_controls, machine);
    if (finish_interruption(machine)) { return; }
    if (button_status != APP_OK) { application_fault(machine, "Button error"); return; }
    if (reset_requested(machine, buttons.reset_pressed)) { return; }
    if (show_state_message(machine) != APP_OK) {
        application_fault(machine, "LCD write error"); return;
    }
    if (reset_requested(machine, false)) { return; }
    bool balancing_at_entry = machine->state == STATE_BALANCING;
    switch (machine->state) {
        case STATE_WAITING_FOR_RFID:
            read_card(machine);
            /* Preserve immediate sampling after an accepted card, but never
             * submit using the button event from before that card was read. */
            if (machine->state != STATE_BALANCING) { return; }
            break;
        case STATE_BALANCING:
            break;
        case STATE_READ_FAILED:
#ifdef PICO_ON_DEVICE
            poll_read_retry(machine);
#endif
            return;
        case STATE_CHECKING:
#ifdef PICO_ON_DEVICE
            poll_submit(machine);
#endif
            return;
        case STATE_TEXT_DISPLAYED:
            /* Keep the captured text visible until Reset. */
            return;
        case STATE_RESETTING:
        case STATE_FAILURE_RECOVERY:
        case STATE_REWARD_SEQUENCE:
        case STATE_FAULT:
        default:
            return;
    }
    if (balancing_at_entry && buttons.submit_pressed && machine->tolerance_configured &&
        machine->sensor_valid) {
        begin_submit(machine);
        return;
    }
    /* BALANCING: sample water and knob, enforce limits,
     * refresh the LCD, then apply the permitted manual pump command. */
    uint16_t level = 0;
    AppStatus water_status = water_level_read_serviced(&level, service_controls, machine);
    if (finish_interruption(machine)) { return; }
    if (water_status != APP_OK || level > 1000u) {
        application_fault(machine, "Sensor error"); return;
    }
    if (reset_requested(machine, false)) { return; }
    machine->current_level = level;
    machine->sensor_valid = true;
    AppStatus pot_status = potentiometer_command(&machine->manual_command);
    if (pot_status != APP_OK) { application_fault(machine, "Knob error"); return; }
#if defined(PICO_ON_DEVICE) && !defined(ABYSSAL_COORDINATOR_TEST)
    PumpCommand requested = machine->manual_command;
#endif
    bool at_pump_limit =
        (machine->manual_command.direction == PUMP_FILL && level >= FULL_STOP_LEVEL) ||
        (machine->manual_command.direction == PUMP_DRAIN && level <= EMPTY_STOP_LEVEL);
    if ((at_pump_limit || machine->manual_command.direction == PUMP_STOP) &&
        state_machine_stop_outputs(machine) != APP_OK) {
        application_fault(machine, "Output stop err"); return;
    }
    if (!service_controls(machine)) { (void)finish_interruption(machine); return; }
    if (balancing_at_entry && buttons.submit_pressed) {
        begin_submit(machine);
        if (reset_requested(machine, false)) { return; }
        if (machine->state != STATE_BALANCING) { return; }
    }
    /* NOT IN CURRICULUM: reuse approved LCD formatting/timeouts; service safety inputs. */
    uint16_t lcd_current = machine->current_level;
#ifdef PICO_ON_DEVICE
    lcd_current = lcd_current_level(machine, lcd_current, time_us_32());
    {   /* Diagnostic only: one balancing reading per second over USB. */
        static uint32_t last_level_print;
        uint32_t now = time_us_32();
        uint16_t raw = 0;
        if ((uint32_t)(now - last_level_print) >= 1000000u && water_level_get_last_raw(&raw) == APP_OK) {
            last_level_print = now;
            printf("LEVEL raw=%u level=%u target=%u\n", (unsigned)raw, (unsigned)level,
                   (unsigned)machine->target_level);
        }
    }
#endif
    AppStatus lcd_status = lcd1602_show_levels_serviced(machine->target_level,
        lcd_current, service_controls, machine);
    if (lcd_status != APP_OK && lcd_status != APP_CANCELLED) {
        machine->lcd_ready = false;
        application_fault(machine, "LCD write error"); return;
    }
    if (finish_interruption(machine)) { return; }
    if (!service_controls(machine)) { (void)finish_interruption(machine); return; }
    if (machine->state != STATE_BALANCING || !machine->target_valid || !machine->sensor_valid) { return; }
    bool inhibited = machine->submit_down || buttons.submit_pressed || at_pump_limit;
    /* NOT IN CURRICULUM: Stage 3 approved existing Pump/L298N actuation for manual BALANCING only. */
    if (!inhibited && pump_apply(machine->manual_command) != APP_OK) {
        application_fault(machine, "Pump error");
        return;
    }
#if defined(PICO_ON_DEVICE) && !defined(ABYSSAL_COORDINATOR_TEST)
#ifdef ABYSSAL_WATER_USB_TRACE
    static bool trace_started;
    static uint32_t trace_start, trace_last;
    if (lcd_status == APP_OK && stdio_usb_connected()) {
        uint32_t now = time_us_32();
        if (!trace_started || now - trace_last >= 1000000u) {
            uint16_t first, median;
            if (water_level_get_last_first_sample(&first) == APP_OK &&
                water_level_get_last_raw(&median) == APP_OK) {
                if (!trace_started) { trace_start = now; }
                trace_started = true;
                trace_last = now;
                printf("WATER ms=%lu gpio=28 adc=2 raw=%u filtered=%u current=%u\n",
                       (unsigned long)((now - trace_start) / 1000u),
                       (unsigned)first, (unsigned)median, (unsigned)lcd_current);
            }
        }
    }
#endif
    if (stdio_usb_connected() && getchar_timeout_us(0) == 'p') {
        const char *direction = requested.direction == PUMP_DRAIN ? "drain" :
                                requested.direction == PUMP_FILL ? "fill" : "stop";
        uint16_t raw = 0;
        AppStatus raw_status = water_level_get_last_raw(&raw);
        unsigned slice = pwm_gpio_to_slice_num(PIN_PUMP_DRAIN_ENABLE);
        unsigned period = pwm_hw->slice[slice].top + 1u;
        unsigned compare_b = pwm_hw->slice[slice].cc >> PWM_CH0_CC_B_LSB;
        unsigned override = (io_bank0_hw->io[PIN_PUMP_DRAIN_ENABLE].ctrl &
                             IO_BANK0_GPIO0_CTRL_OUTOVER_BITS) >> IO_BANK0_GPIO0_CTRL_OUTOVER_LSB;
        unsigned high_counts = 0;
        if (gpio_get_function(PIN_PUMP_DRAIN_ENABLE) == GPIO_FUNC_PWM &&
            override == GPIO_OVERRIDE_NORMAL && (pwm_hw->en & (1u << slice))) {
            high_counts = compare_b < period ? compare_b : period;
        }
        printf("Knob: %s %u%% raw=%u raw_status=%d level=%u cutoff=%u apply=%s GP9=%u/%u\n",
               direction, (unsigned)requested.speed_percent, (unsigned)raw, (int)raw_status,
               (unsigned)level, (unsigned)at_pump_limit, inhibited ? "blocked" : "ok",
               high_counts, period);
    }
#endif
}
