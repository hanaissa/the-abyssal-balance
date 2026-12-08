#include "StateMachine.h"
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
#endif

/* Pending approval: zero values below are inactive placeholders, not defaults.
 * Enable only after all five values have been explicitly agreed. */
static const bool gameplay_values_approved = false;
static const uint16_t gameplay_tolerance = 0; /* Allowed error on calibrated 0..1000 scale. */
static const uint32_t gameplay_handshake_us = 0; /* Total handshake-state budget, microseconds. */
static const uint32_t gameplay_transfer_us = 0; /* Frame transmission budget, microseconds. */
static const uint32_t gameplay_ocr_us = 0; /* OCR reply budget, microseconds. */
static const uint32_t gameplay_uv_settling_us = 0; /* Measured delay after UV ON, microseconds. */

static AppStatus stop_outputs(StateMachine *machine);

static void clear_session(StateMachine *machine) {
    camera_transport_cancel(&machine->transport);
    response_line_reset(&machine->reply_line);
    machine->reward_uv_on = false;
    machine->uv_on_since = 0;
    machine->capture_ready = false;
    machine->target_level = 0;
    machine->target_valid = false;
    machine->level_validated = false;
    machine->current_level = 0;
    machine->sensor_valid = false;
    machine->message_valid = false;
    machine->manual_command.direction = PUMP_STOP;
    machine->manual_command.speed_percent = 0;
    for (unsigned i = 0; i < sizeof machine->recognized_text; ++i) {
        machine->recognized_text[i] = '\0';
    }
    /* Keep the token retired across Reset/fault until a new card advances it. */
}

static void enter_fault(StateMachine *machine) {
    (void)stop_outputs(machine);
    clear_session(machine);
    machine->started = false;
    machine->state = STATE_FAULT;
}

static bool store_text(StateMachine *machine, const char *text) {
    if (text == NULL) { return false; }
    unsigned length = 0;
    while (length < sizeof machine->recognized_text && text[length] != '\0') {
        ++length;
    }
    if (length == 0 || length >= sizeof machine->recognized_text) {
        return false;
    }
    for (unsigned i = 0; i < length; ++i) {
        machine->recognized_text[i] = text[i];
    }
    machine->recognized_text[length] = '\0';
    return true;
}

void state_machine_init(StateMachine *machine) {
    if (machine == NULL) { return; }
    camera_transport_init(&machine->transport);
    machine->handshake_budget = machine->transfer_budget = machine->ocr_budget = 0;
    machine->reward_configured = false;
    machine->session_id = 0;
    machine->submission_tolerance = 0;
    machine->tolerance_configured = false;
    machine->started = false;
    machine->lcd_ready = false;
    machine->uv_ready = false;
    machine->reset_held = false;
    machine->submit_down = false;
    machine->controls_interrupted = false;
    machine->message_state = STATE_WAITING_FOR_RFID;
    clear_session(machine);
    machine->state = STATE_WAITING_FOR_RFID;
}

AppStatus state_machine_set_tolerance(StateMachine *machine, uint16_t tolerance) {
    if (machine == NULL || tolerance > 1000u) { return APP_ERROR; }
    if (machine->state == STATE_CHECKING || machine->level_validated) {
        return APP_NOT_READY;
    }
    machine->submission_tolerance = tolerance;
    machine->tolerance_configured = true;
    machine->message_valid = false;
    return APP_OK;
}

AppStatus state_machine_set_reward_budgets(StateMachine *machine,
    uint32_t handshake, uint32_t transfer, uint32_t ocr) {
    if (machine == NULL || handshake == 0 || transfer == 0 || ocr == 0 ||
        handshake > 0x7fffffffu || transfer > 0x7fffffffu || ocr > 0x7fffffffu) { return APP_ERROR; }
    if (machine->state == STATE_REWARD_SEQUENCE) { return APP_NOT_READY; }
    machine->handshake_budget = handshake;
    machine->transfer_budget = transfer;
    machine->ocr_budget = ocr;
    machine->reward_configured = true;
    return APP_OK;
}
AppStatus state_machine_reward_ready(StateMachine *machine, uint32_t session_id) {
    if (machine == NULL) { return APP_ERROR; }
    if (machine->state != STATE_REWARD_SEQUENCE || !machine->reward_uv_on ||
        machine->session_id != session_id || !machine->level_validated) { return APP_NOT_READY; }
    machine->capture_ready = true;
    return APP_OK;
}

void state_machine_update(StateMachine *machine, const AppEvent *event) {
    if (machine == NULL || event == NULL) { return; }
    if (event->fault_requested || event->type == APP_EVENT_ERROR) {
        enter_fault(machine);
        return;
    }
    if (machine->state == STATE_FAULT) { return; }
    if (event->reset_requested || event->type == APP_EVENT_RESET) {
        if (stop_outputs(machine) != APP_OK) { enter_fault(machine); return; }
        clear_session(machine);
        machine->state = STATE_RESETTING;
        return;
    }

    switch (machine->state) {
        case STATE_WAITING_FOR_RFID:
            if (event->type == APP_EVENT_RFID_AUTHORIZED &&
                event->target_level <= 1000u) {
                /* Fail closed rather than wrap and accept a retired token. */
                if (machine->session_id == 0xffffffffu) {
                    enter_fault(machine);
                    return;
                }
                clear_session(machine);
                ++machine->session_id;
                machine->target_level = event->target_level;
                machine->target_valid = true;
                machine->state = STATE_BALANCING;
            }
            break;
        case STATE_BALANCING:
            if (event->type == APP_EVENT_SUBMIT && stop_outputs(machine) != APP_OK) {
                enter_fault(machine); return;
            }
            if (event->type == APP_EVENT_SUBMIT && machine->target_valid &&
                event->sensor_valid && event->current_level <= 1000u &&
                machine->tolerance_configured) {
                machine->current_level = event->current_level;
                machine->sensor_valid = true;
                machine->state = STATE_CHECKING;
            }
            break;
        case STATE_CHECKING:
            if (machine->target_valid && machine->sensor_valid &&
                machine->tolerance_configured && event->session_id == machine->session_id) {
                bool matches = water_level_within_tolerance(machine->current_level,
                    machine->target_level, machine->submission_tolerance);
                if (event->type == APP_EVENT_CHECK_PASSED && matches) {
                    machine->level_validated = true;
                    machine->state = STATE_REWARD_SEQUENCE;
                } else if (event->type == APP_EVENT_CHECK_FAILED && !matches) {
                    machine->level_validated = false;
                    machine->state = STATE_FAILURE_RECOVERY;
                }
            }
            break;
        case STATE_REWARD_SEQUENCE:
            if (event->type == APP_EVENT_READ_FAILED && event->session_id == machine->session_id) {
                if (stop_outputs(machine) != APP_OK) { enter_fault(machine); return; }
                camera_transport_cancel(&machine->transport);
                response_line_reset(&machine->reply_line);
                machine->capture_ready = false;
                machine->state = STATE_READ_FAILED;
                return;
            }
            if (event->type == APP_EVENT_OCR_READY && machine->target_valid &&
                machine->level_validated && event->session_id == machine->session_id &&
                store_text(machine, event->text)) {
                if (stop_outputs(machine) != APP_OK) { enter_fault(machine); return; }
                camera_transport_cancel(&machine->transport);
                machine->state = STATE_TEXT_DISPLAYED;
            }
            break;
        case STATE_RESETTING:
            if (event->type == APP_EVENT_RESET_COMPLETE) {
                machine->state = STATE_WAITING_FOR_RFID;
            }
            break;
        case STATE_FAILURE_RECOVERY:
        case STATE_TEXT_DISPLAYED:
        case STATE_READ_FAILED:
            /* Recovery/retry policy is intentionally not implemented yet. */
            break;
        default:
            enter_fault(machine);
            break;
    }
}

SystemState state_machine_state(const StateMachine *machine) {
    return machine ? machine->state : STATE_FAULT;
}

static AppStatus stop_outputs(StateMachine *machine) {
    /* NOT IN CURRICULUM: Stage 2 approved pump_stop/L298N shutdown only. */
    pump_stop();
    machine->manual_command.direction = PUMP_STOP;
    machine->manual_command.speed_percent = 0;
    machine->reward_uv_on = false;
    if (machine->uv_ready) { return uv_led_set(false); }
    return APP_OK;
}

static AppStatus show_message(StateMachine *machine, const char *first, const char *second) {
    if (!machine->lcd_ready) { return APP_NOT_READY; }
    /* NOT IN CURRICULUM: Stage 2 approved LCD rows, timeout and timing dependencies. */
    AppStatus status = lcd1602_show_lines(first, second);
    machine->message_valid = status == APP_OK;
    if (status != APP_OK) { machine->lcd_ready = false; }
    if (status == APP_OK) { machine->message_state = machine->state; }
    return status;
}

/* State changes replace messages; ordinary balancing refreshes do not.
 * No timed sleep or unapproved recovery/reward completion is introduced. */
static AppStatus show_state_message(StateMachine *machine) {
    if (machine->message_valid && machine->message_state == machine->state) {
        return APP_OK;
    }
    switch (machine->state) {
        case STATE_WAITING_FOR_RFID:
            return show_message(machine, "Tap target card", "");
        case STATE_RESETTING:
            return show_message(machine, "Resetting...", "");
        case STATE_REWARD_SEQUENCE:
            return show_message(machine, "Submitted", "Correct!");
        case STATE_FAILURE_RECOVERY:
            return show_message(machine, "Submitted", "Incorrect");
        case STATE_READ_FAILED:
            return show_message(machine, "Read failed", "");
        case STATE_TEXT_DISPLAYED: {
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
    (void)stop_outputs(machine);
    if (machine->lcd_ready && show_message(machine, message, "") != APP_OK) {
        machine->lcd_ready = false;
    }
}

void state_machine_start(StateMachine *machine) {
    if (machine == NULL || machine->started || machine->state != STATE_WAITING_FOR_RFID ||
        machine->target_valid) { return; }
    /* NOT IN CURRICULUM: Stage 2 approved pump_init's existing safe PWM initialization. */
    AppStatus pump_status = pump_init();
    if (uv_led_init() == APP_OK) { machine->uv_ready = true; }
    AppStatus stop_status = stop_outputs(machine);
    if (pump_status != APP_OK || !machine->uv_ready || stop_status != APP_OK) {
        application_fault(machine, "Output init err");
        return;
    }
    if (gameplay_values_approved &&
        (gameplay_uv_settling_us > 0x7fffffffu ||
         state_machine_set_tolerance(machine,gameplay_tolerance) != APP_OK ||
         state_machine_set_reward_budgets(machine,gameplay_handshake_us,
             gameplay_transfer_us,gameplay_ocr_us) != APP_OK)) {
        enter_fault(machine);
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
    /* NOT IN CURRICULUM: Stage 4A approved existing OV7670 camera implementation; camera owns I2C1. */
    if (camera_init() != APP_OK) { application_fault(machine, "Camera init err"); return; }
    /* NOT IN CURRICULUM: Stage 2 approved RC522/SPI/library call chain. */
    AppStatus rfid_status = rc522_init();
    /* NOT IN CURRICULUM: Stage 2/4A approved existing LCD initialization/timing on camera-owned I2C1. */
    if (lcd1602_init_shared_bus() != APP_OK) {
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
        if (stop_outputs(machine) != APP_OK) {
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
        application_fault(machine, "RFID read error"); return;
    }
    if (reset_pending || status == APP_NOT_READY) { return; }
    uint16_t target = 0;
    /* NOT IN CURRICULUM: Stage 2 approved read-only RC522 card-memory transaction. */
    status = rc522_read_target_level(&uid, &target);
    reset_pending = reset_requested(machine, false);
    if (status == APP_ERROR) { application_fault(machine, "RFID read error"); return; }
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

static void submit_level(StateMachine *machine) {
    if (stop_outputs(machine) != APP_OK) {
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
    if (water_level_within_tolerance(machine->current_level, machine->target_level,
                                     machine->submission_tolerance)) {
        event.type = APP_EVENT_CHECK_PASSED;
    } else {
        event.type = APP_EVENT_CHECK_FAILED;
    }
    state_machine_update(machine, &event);
    if (stop_outputs(machine) != APP_OK) {
        application_fault(machine, "Output stop err");
    } else if (show_state_message(machine) != APP_OK) {
        application_fault(machine, "LCD write error");
    }
    /* Results remain readable until the next state event or Reset. Reward
     * and recovery hardware remain deferred; pumps and UV stay OFF. */
}

/* Called from bounded driver work, never from an interrupt. No display calls:
 * an interrupted LCD byte must finish before another message is written. */
static bool service_controls(void *context) {
    StateMachine *machine = context;
    if (machine->controls_interrupted) { return false; }
    ButtonEvents buttons = {false, false};
    if (buttons_poll(&buttons) != APP_OK) {
        enter_fault(machine);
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
    if (buttons.submit_pressed && machine->state == STATE_BALANCING && stop_outputs(machine) != APP_OK) {
        enter_fault(machine);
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

static void reward_read_failed(StateMachine *machine) {
    AppEvent failed = {APP_EVENT_READ_FAILED,0,NULL,machine->session_id,false,false,false,0};
    state_machine_update(machine,&failed);
    if (machine->state == STATE_READ_FAILED && show_state_message(machine) != APP_OK) {
        application_fault(machine,"LCD write error");
    }
}
#ifdef PICO_ON_DEVICE
/* No LCD/USB output or camera release from inside a sender callback. */
static bool reward_service(void *context) {
    StateMachine *machine = context;
    if (!service_controls(machine) || machine->state != STATE_REWARD_SEQUENCE) { return false; }
    /* NOT IN CURRICULUM: Stage 4A approved existing USB connection check. */
    return stdio_usb_connected() &&
        (uint32_t)(time_us_32()-machine->transport.since) < machine->transfer_budget;
}
#endif
static void reward_poll(StateMachine *machine) {
    if (!machine->target_valid || !machine->level_validated) {
        application_fault(machine,"Reward not valid"); return;
    }
    /* No guessed communication policy or UV timing. Ordinary gameplay and
     * Reset still work while these production decisions remain pending. */
    if (!machine->reward_configured) { return; }
#ifdef PICO_ON_DEVICE
    /* NOT IN CURRICULUM: Stage 4A approved existing USB connection check. */
    if (!stdio_usb_connected()) {
        if (machine->transport.state != CAMERA_UNSYNCHRONIZED) { reward_read_failed(machine); }
        return;
    }
    uint32_t now = time_us_32();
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
                    if (show_state_message(machine) != APP_OK) { application_fault(machine,"LCD write error"); }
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
    if (!machine->capture_ready && gameplay_values_approved &&
        (uint32_t)(time_us_32()-machine->uv_on_since) >= gameplay_uv_settling_us) {
        (void)state_machine_reward_ready(machine,machine->session_id);
    }
    if (!machine->capture_ready) { return; }
    if (!service_controls(machine)) { (void)finish_interruption(machine); return; }
    CameraFrame frame;
    /* NOT IN CURRICULUM: Stage 4A approved existing real OV7670 capture/get_frame. Capture blocks. */
    AppStatus capture_status = camera_capture();
    AppStatus uv_status = uv_led_set(false);
    machine->reward_uv_on = false;
    machine->capture_ready = false;
    uint32_t crc = 0;
    AppStatus send_status = APP_ERROR;
    if (uv_status != APP_OK) { enter_fault(machine); }
    if (machine->state == STATE_REWARD_SEQUENCE && service_controls(machine) && capture_status == APP_OK) {
        /* NOT IN CURRICULUM: Stage 4A approved existing camera-owned frame view. */
        if (camera_get_frame(&frame) == APP_OK) {
            machine->transport.since = time_us_32();
            /* NOT IN CURRICULUM: Stage 4A approved shared existing USB/CRC sender. */
            send_status = camera_transport_send_frame(&frame,&crc,reward_service,machine);
        }
    }
    /* NOT IN CURRICULUM: Stage 4A approved frame release on every outcome, after sender unwinds. */
    camera_release_frame();
    if (finish_interruption(machine) || machine->state != STATE_REWARD_SEQUENCE) { return; }
    if (send_status != APP_OK) { reward_read_failed(machine); return; }
    camera_transport_await_reply(&machine->transport,crc,time_us_32());
#else
    reward_read_failed(machine);
#endif
}

void state_machine_poll(StateMachine *machine) {
    if (machine == NULL) { return; }
    machine->controls_interrupted = false;
    /* Retain an authorized balancing command between iterations. Every other
     * state, including unconfigured recovery, is forced OFF before any work. */
    if (machine->state != STATE_BALANCING && machine->state != STATE_REWARD_SEQUENCE &&
        stop_outputs(machine) != APP_OK) {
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
        stop_outputs(machine) != APP_OK) { application_fault(machine, "Output stop err"); return; }
    if (machine->state == STATE_REWARD_SEQUENCE) {
        /* NOT IN CURRICULUM: approved pump_stop OFF-only path during reward. */
        pump_stop();
        if (reset_requested(machine, false)) { return; }
        if (show_state_message(machine) != APP_OK) { application_fault(machine, "LCD write error"); return; }
        reward_poll(machine);
        return;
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
    if (machine->state == STATE_WAITING_FOR_RFID) { read_card(machine); }
    if (machine->state != STATE_BALANCING) { return; }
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
    if (machine->manual_command.direction == PUMP_STOP && stop_outputs(machine) != APP_OK) {
        application_fault(machine, "Output stop err"); return;
    }
    if (!service_controls(machine)) { (void)finish_interruption(machine); return; }
    if (balancing_at_entry && buttons.submit_pressed) {
        submit_level(machine);
        if (reset_requested(machine, false)) { return; }
        if (machine->state != STATE_BALANCING) { return; }
    }
    /* NOT IN CURRICULUM: reuse approved LCD formatting/timeouts; service safety inputs. */
    AppStatus lcd_status = lcd1602_show_levels_serviced(machine->target_level,
        machine->current_level, service_controls, machine);
    if (lcd_status != APP_OK && lcd_status != APP_CANCELLED) {
        machine->lcd_ready = false;
        application_fault(machine, "LCD write error"); return;
    }
    if (finish_interruption(machine)) { return; }
    if (!service_controls(machine)) { (void)finish_interruption(machine); return; }
    if (machine->state != STATE_BALANCING || !machine->target_valid ||
        !machine->sensor_valid || machine->submit_down || buttons.submit_pressed) { return; }
    /* NOT IN CURRICULUM: Stage 3 approved existing Pump/L298N actuation for manual BALANCING only. */
    if (pump_apply(machine->manual_command) != APP_OK) {
        application_fault(machine, "Pump error");
    }
}
