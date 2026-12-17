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
#include "pico/stdio_usb.h"
#endif

enum {
    FAILED_DRAIN_PERCENT = 100,
    FAILED_DRAIN_MAX_US = 5000000
};

enum {
    EMPTY_LEVEL = 0,
    FULL_LEVEL = 1000,
    EMPTY_STOP_LEVEL = PUMP_EMPTY_STOP_LEVEL,
    FULL_STOP_LEVEL = PUMP_FULL_STOP_LEVEL,
    RESET_DRAIN_PERCENT = 100,
    RESET_TIMEOUT_US = 60u * 1000000u,
    REWARD_LAPTOP_WAIT_US = 15000000,
    REWARD_HANDSHAKE_US = 2000000,
    REWARD_TRANSFER_US = 5000000,
    REWARD_OCR_US = 15000000,
    UV_SETTLING_US = 100000,
    UV_REWARD_TIMEOUT_US = 15000000,
    READ_RETRY_US = 500000,
    CHECK_SETTLE_US = 2000000,
    CHECK_SAMPLE_INTERVAL_US = 500000,
    CHECK_TIMEOUT_US = 8000000,
    CHECK_RETRY_MESSAGE_US = 1000000,
    CHECK_WINDOW = 3,
    CHECK_MAX_LEVEL_RANGE = 8
};

/* The firmware is FreeRTOS-only (course requirement). The old super-loop
 * build was removed; every io_* helper below goes through an RTOS task. */
#if !(defined(ABYSSAL_USE_FREERTOS) && ABYSSAL_USE_FREERTOS)
#error "Build with -DABYSSAL_USE_FREERTOS=1: the super-loop build was removed"
#endif
#include "AppRtos.h"

#ifndef ABYSSAL_COORDINATOR_TEST
int main(void) {
    static StateMachine machine;
    app_rtos_create_objects();
    state_machine_init(&machine);
    state_machine_start(&machine);
    app_rtos_start(&machine);
}
#endif

#define LOG(...) do { app_rtos_usb_lock(); printf(__VA_ARGS__); app_rtos_usb_unlock(); } while (0)
static void io_usb_lock(void) { app_rtos_usb_lock(); }
static void io_usb_unlock(void) { app_rtos_usb_unlock(); }

static AppStatus io_buttons_raw(ButtonEvents *buttons) {
    app_rtos_buttons_raw(buttons);
    return APP_OK;
}

static AppStatus io_buttons_presses(ButtonEvents *buttons,
    bool (*service)(void *context), void *context) {
    if (service != NULL && !service(context)) { return APP_NOT_READY; }
    app_rtos_buttons_take_presses(buttons);
    return APP_OK;
}

static AppStatus io_water_level(uint16_t *level, bool (*service)(void *context), void *context) {
    *level = 0;
    if (service != NULL && !service(context)) { return APP_NOT_READY; }
    SensorSnapshot snapshot;
    if (app_rtos_sensor_latest(&snapshot) != APP_OK) { return APP_ERROR; }
    if (snapshot.water_status != APP_OK) { return snapshot.water_status; }
    *level = snapshot.level;
    return APP_OK;
}

static AppStatus io_water_raw(uint16_t *raw) {
    SensorSnapshot snapshot;
    *raw = 0;
    if (app_rtos_sensor_latest(&snapshot) != APP_OK) { return APP_NOT_READY; }
    *raw = snapshot.raw;
    return snapshot.raw_status;
}

static AppStatus io_knob(PumpCommand *command) {
    SensorSnapshot snapshot;
    command->direction = PUMP_STOP;
    command->speed_percent = 0;
    if (app_rtos_sensor_latest(&snapshot) != APP_OK) { return APP_ERROR; }
    *command = snapshot.knob;
    return snapshot.knob_status;
}

static AppStatus io_pump_apply(PumpCommand command) {
    return app_rtos_pump_request(command);
}

static AppStatus io_lcd_lines(StateMachine *machine, const char *first, const char *second) {
    machine->lcd_levels_shown = false;
    return app_rtos_display_lines(first, second);
}

static AppStatus io_lcd_levels(StateMachine *machine, uint16_t target, uint16_t current,
    bool (*service)(void *context), void *context) {
    if (service != NULL && !service(context)) { return APP_CANCELLED; }
    if (machine->lcd_levels_shown && machine->lcd_shown_target == target &&
        machine->lcd_shown_current == current) { return APP_OK; }
    if (app_rtos_display_levels(target, current) == APP_OK) {
        machine->lcd_levels_shown = true;
        machine->lcd_shown_target = target;
        machine->lcd_shown_current = current;
    }
    return APP_OK;
}

#ifdef PICO_ON_DEVICE
static int io_usb_read_byte(void) {
    return app_rtos_usb_read_byte();
}
#endif

static AppStatus show_message(StateMachine *machine, const char *first, const char *second) {
    if (!machine->lcd_ready) { return APP_NOT_READY; }
    AppStatus status = io_lcd_lines(machine, first, second);
    machine->message_valid = status == APP_OK;
    if (status != APP_OK) { machine->lcd_ready = false; }
    if (status == APP_OK) { machine->message_state = machine->state; }
    return status;
}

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
            format_submitted_level(level_row, machine->current_level);
            return show_message(machine, level_row, "Reading code...");
        case STATE_FAILURE_RECOVERY:
            format_submitted_level(level_row, machine->current_level);
            return show_message(machine, level_row, "Failed. Draining");
        case STATE_READ_FAILED:
            return show_message(machine, "Read failed", "Retrying...");
        case STATE_TEXT_DISPLAYED: {
            if (text_length(machine->recognized_text, 17) <= 16) {
                return show_message(machine, "Code Captured:", machine->recognized_text);
            }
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
    (void)state_machine_stop_outputs(machine);
    if (machine->lcd_ready && show_message(machine, message, "") != APP_OK) {
        machine->lcd_ready = false;
    }
}

void state_machine_start(StateMachine *machine) {
    if (machine == NULL || machine->started || machine->state != STATE_WAITING_FOR_RFID ||
        machine->target_valid) { return; }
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
    AppStatus rfid_status = rc522_init();
    if (lcd1602_init() != APP_OK) {
        application_fault(machine, "LCD init error");
        return;
    }
    machine->lcd_ready = true;
    if (rfid_status != APP_OK) {
        /* Not a fault: read_card() re-initializes the reader on every retry. */
        LOG("RFID diagnostic: reader init failed, will retry\n");
    }
    machine->started = true;
    if (show_message(machine, "Tap target card", "") != APP_OK) {
        application_fault(machine, "LCD write error");
    }
}

static bool reset_requested(StateMachine *machine, bool debounced_reset) {
    ButtonEvents buttons = {false, false};
    if (io_buttons_raw(&buttons) != APP_OK) {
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

/* Any RFID problem is not a fault: ask the player to scan again and retry on
 * the next poll. The message is written once, not on every 20 ms retry. */
static void rfid_retry(StateMachine *machine) {
    io_usb_lock();
    (void)rc522_init();   /* recovers a reader that failed or glitched */
    io_usb_unlock();
    if (machine->rfid_retry_shown) { return; }
    if (show_message(machine, "Scan card again", "") != APP_OK) {
        application_fault(machine, "LCD write error");
        return;
    }
    machine->rfid_retry_shown = true;
}

static void read_card(StateMachine *machine) {
    RfidUid uid = {0};
    io_usb_lock();
    AppStatus status = rc522_poll(&uid);
    io_usb_unlock();
    bool reset_pending = reset_requested(machine, false);
    if (reset_pending || status == APP_NOT_READY) { return; }
    if (status != APP_OK) {
        LOG("RFID diagnostic: %s, status=%d, retrying\n", rc522_scan_error(), (int)status);
        rfid_retry(machine); return;
    }
    LOG("RFID diagnostic: selected UID");
    for (unsigned i = 0; i < uid.length; ++i) {
        LOG(" %02X", (unsigned)uid.uid[i]);
    }
    LOG("; reading stored target\n");
    uint16_t target = 0;
    io_usb_lock();
    status = rc522_read_target_level(&uid, &target);
    io_usb_unlock();
    reset_pending = reset_requested(machine, false);
    LOG("RFID diagnostic: target status=%d value=%u\n", (int)status, (unsigned)target);
    if (reset_pending) { return; }
    if (status != APP_OK || target > 1000u) {   /* read failed or invalid card */
        rfid_retry(machine); return;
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
        LOG("Submission skipped: submission tolerance is not configured.\n");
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

static bool service_controls(void *context) {
    StateMachine *machine = context;
    if (machine->controls_interrupted) { return false; }
    ButtonEvents buttons = {false, false};
    if (io_buttons_raw(&buttons) != APP_OK) {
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
static void check_unstable(StateMachine *machine, uint32_t now, uint32_t elapsed) {
    LOG("CHECK unstable after %u samples, %lums\n", machine->check_samples,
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
    uint16_t level, raw;
    AppStatus status = io_water_level(&level, service_controls, machine);
    if (finish_interruption(machine)) { return; }
    if (!service_controls(machine)) { (void)finish_interruption(machine); return; }
    if (status != APP_OK || level > FULL_LEVEL || io_water_raw(&raw) != APP_OK) {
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
        LOG("CHECK sample=%u t=%lums raw=%u level=%u\n", machine->check_samples,
               (unsigned long)(elapsed / 1000u), (unsigned)raw, (unsigned)level);
        if (machine->check_samples >= CHECK_WINDOW && elapsed < CHECK_TIMEOUT_US) {
            uint16_t low = machine->check_levels[0], high = machine->check_levels[0];
            for (unsigned i = 1; i < CHECK_WINDOW; ++i) {
                if (machine->check_levels[i] < low) { low = machine->check_levels[i]; }
                if (machine->check_levels[i] > high) { high = machine->check_levels[i]; }
            }
            if (high - low <= CHECK_MAX_LEVEL_RANGE) {
                LOG("CHECK settled: last %u levels %u..%u, judged level=%u target=%u\n",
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
    if (!stdio_usb_connected()) {
        if (machine->transport.state != CAMERA_UNSYNCHRONIZED) { reward_read_failed(machine); }
        return;
    }
    if (!machine->reward_announced) {
        LOG("REWARD1\n");
        machine->reward_announced = true;
    }
    if (machine->transport.state != CAMERA_SENDING && camera_transport_timed_out(&machine->transport,
        now,machine->transport.state == CAMERA_AWAITING_OCR ? machine->ocr_budget : machine->handshake_budget)) {
        reward_read_failed(machine); return;
    }
    if (machine->transport.state != CAMERA_SENDING) {
        for (unsigned i = 0; i < RESPONSE_CAPACITY; ++i) {
            int byte = io_usb_read_byte();
            if (byte < 0) { break; }
            AppStatus status = response_line_feed(&machine->reply_line,byte);
            if (status != APP_NOT_READY) {
                if (status == APP_OK && machine->transport.state == CAMERA_AWAITING_OCR &&
                    machine->reply_line.size >= 5 && machine->reply_line.data[0] == 'O') {
                    char text[33];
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
                    io_usb_lock();
                    (void)camera_transport_command(&machine->transport,machine->reply_line.data,
                        machine->reply_line.size,now,true);
                    io_usb_unlock();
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
    if (!machine->capture_ready &&
        (uint32_t)(time_us_32()-machine->uv_on_since) >= UV_SETTLING_US) {
        (void)state_machine_reward_ready(machine,machine->session_id);
    }
    if (!machine->capture_ready) { return; }
    if (!service_controls(machine)) { (void)finish_interruption(machine); return; }
    machine->capture_ready = false;
    uint32_t sent_at = time_us_32();
    io_usb_lock();
    AppStatus send_status = camera_transport_request_webcam(&machine->transport, sent_at);
    io_usb_unlock();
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
static bool service_reset_drain(void *context) {
    StateMachine *machine = context;
    if ((uint32_t)(time_us_32() - machine->reset_started_at) >= RESET_TIMEOUT_US) {
        pump_stop();
        return false;
    }
    return service_controls(machine);
}

static void trace_drain(const char *name, uint32_t started_at, uint16_t level) {
    static uint32_t last_print;
    uint32_t now = time_us_32();
    if ((uint32_t)(now - last_print) < 250000u) { return; }
    last_print = now;
    uint16_t raw = 0;
    (void)io_water_raw(&raw);
    LOG("%s t=%lums raw=%u level=%u\n", name,
           (unsigned long)((uint32_t)(now - started_at) / 1000u), (unsigned)raw, (unsigned)level);
}

static void poll_reset_drain(StateMachine *machine) {
    if (!machine->reset_timer_started) {
        machine->reset_started_at = time_us_32();
        machine->reset_timer_started = true;
    }
    if ((uint32_t)(time_us_32() - machine->reset_started_at) >= RESET_TIMEOUT_US) {
        uint16_t raw = 0;
        (void)io_water_raw(&raw);
        LOG("RESET drain timeout after %lums, last raw=%u (empty needs level <= %u)\n",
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
    AppStatus status = io_water_level(&level, service_reset_drain, machine);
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
        LOG("RESET empty reached, level=%u\n", (unsigned)level);
        AppEvent complete = {APP_EVENT_RESET_COMPLETE,0,NULL,0,false,false,false,0};
        state_machine_update(machine, &complete);
        if (machine->state == STATE_FAULT) { application_fault(machine, "Output stop err"); return; }
        if (show_state_message(machine) != APP_OK) { application_fault(machine, "LCD write error"); }
        return;
    }
    PumpCommand drain = {PUMP_DRAIN, RESET_DRAIN_PERCENT};
    if (io_pump_apply(drain) != APP_OK) { application_fault(machine, "Drain pump error"); }
}

static bool penalty_elapsed(const StateMachine *machine) {
    return (uint32_t)(time_us_32() - machine->penalty_started_at) >= FAILED_DRAIN_MAX_US;
}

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
    AppStatus status = io_water_level(&level, service_penalty_drain, machine);
    if (finish_interruption(machine)) { return; }
    if (penalty_elapsed(machine)) { finish_penalty(machine); return; }
    if (status != APP_OK || level > FULL_LEVEL) {
        application_fault(machine, "Sensor error");
        return;
    }
    trace_drain("FAILDRAIN", machine->penalty_started_at, level);
    if (reset_requested(machine, false)) { pump_stop(); return; }
    if (level <= EMPTY_STOP_LEVEL) {
        finish_penalty(machine);
        return;
    }
    PumpCommand drain = {PUMP_DRAIN, FAILED_DRAIN_PERCENT};
    if (io_pump_apply(drain) != APP_OK) { application_fault(machine, "Drain pump error"); }
}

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
    uint32_t failures = app_rtos_take_failures();
    if (failures != 0 && machine->state != STATE_FAULT) {
        if (failures & RTOS_FAIL_LCD) {
            machine->lcd_ready = false;
            application_fault(machine, "LCD write error");
        } else if (failures & RTOS_FAIL_PUMP) {
            application_fault(machine, "Pump error");
        } else {
            application_fault(machine, "Button error");
        }
        return;
    }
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
    switch (machine->state) {
    case STATE_REWARD_SEQUENCE:
        pump_stop();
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
    AppStatus button_status = io_buttons_presses(&buttons, service_controls, machine);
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
    uint16_t level = 0;
    AppStatus water_status = io_water_level(&level, service_controls, machine);
    if (finish_interruption(machine)) { return; }
    if (water_status != APP_OK || level > 1000u) {
        application_fault(machine, "Sensor error"); return;
    }
    if (reset_requested(machine, false)) { return; }
    machine->current_level = level;
    machine->sensor_valid = true;
    AppStatus pot_status = io_knob(&machine->manual_command);
    if (pot_status != APP_OK) { application_fault(machine, "Knob error"); return; }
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
    uint16_t lcd_current = machine->current_level;
#ifdef PICO_ON_DEVICE
    lcd_current = lcd_current_level(machine, lcd_current, time_us_32());
    {
        static uint32_t last_level_print;
        uint32_t now = time_us_32();
        uint16_t raw = 0;
        if ((uint32_t)(now - last_level_print) >= 1000000u && io_water_raw(&raw) == APP_OK) {
            last_level_print = now;
            LOG("LEVEL raw=%u level=%u target=%u\n", (unsigned)raw, (unsigned)level,
                   (unsigned)machine->target_level);
        }
    }
#endif
    AppStatus lcd_status = io_lcd_levels(machine, machine->target_level,
        lcd_current, service_controls, machine);
    if (lcd_status != APP_OK && lcd_status != APP_CANCELLED) {
        machine->lcd_ready = false;
        application_fault(machine, "LCD write error"); return;
    }
    if (finish_interruption(machine)) { return; }
    if (!service_controls(machine)) { (void)finish_interruption(machine); return; }
    if (machine->state != STATE_BALANCING || !machine->target_valid || !machine->sensor_valid) { return; }
    bool inhibited = machine->submit_down || buttons.submit_pressed || at_pump_limit;
    if (!inhibited && io_pump_apply(machine->manual_command) != APP_OK) {
        application_fault(machine, "Pump error");
        return;
    }
}
