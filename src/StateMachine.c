#include "StateMachine.h"
#include "Pump.h"
#include "UV_LED.h"
#include "WaterLevel.h"
#include <stddef.h>

static void clear_session(StateMachine *machine) {
    camera_transport_cancel(&machine->transport);
    response_line_reset(&machine->reply_line);
    machine->reward_uv_on = false;
    machine->reward_wait_started = false;
    machine->reward_wait_since = 0;
    machine->reward_announced = false;
    machine->uv_on_since = 0;
    machine->capture_ready = false;
    machine->reset_timer_started = false;
    machine->reset_started_at = 0;
    machine->penalty_timer_started = false;
    machine->penalty_started_at = 0;
    machine->retry_timer_started = false;
    machine->read_failed_at = 0;
    machine->target_level = 0;
    machine->target_valid = false;
    machine->level_validated = false;
    machine->current_level = 0;
    machine->lcd_level_valid = false;
    machine->sensor_valid = false;
    machine->check_samples = 0;
    machine->check_retry = false;
    machine->message_valid = false;
    machine->manual_command.direction = PUMP_STOP;
    machine->manual_command.speed_percent = 0;
    for (unsigned i = 0; i < sizeof machine->recognized_text; ++i) {
        machine->recognized_text[i] = '\0';
    }
    /* Keep the token retired across Reset/fault until a new card advances it. */
}

void state_machine_enter_fault(StateMachine *machine) {
    (void)state_machine_stop_outputs(machine);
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
        state_machine_enter_fault(machine);
        return;
    }
    if (machine->state == STATE_FAULT) { return; }
    if (event->reset_requested || event->type == APP_EVENT_RESET) {
        if (state_machine_stop_outputs(machine) != APP_OK) { state_machine_enter_fault(machine); return; }
        if (machine->state == STATE_RESETTING) { return; }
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
                    state_machine_enter_fault(machine);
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
            if (event->type == APP_EVENT_SUBMIT && state_machine_stop_outputs(machine) != APP_OK) {
                state_machine_enter_fault(machine); return;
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
            if (event->type == APP_EVENT_CHECK_UNSTABLE && machine->target_valid &&
                event->session_id == machine->session_id) {
                machine->sensor_valid = false;
                machine->state = STATE_BALANCING;
                break;
            }
            if (machine->target_valid && machine->sensor_valid &&
                machine->tolerance_configured && event->session_id == machine->session_id) {
                bool matches = water_level_within_tolerance(machine->current_level,
                    machine->target_level, machine->submission_tolerance);
                if (event->type == APP_EVENT_CHECK_PASSED && matches) {
                    machine->level_validated = true;
                    machine->state = STATE_REWARD_SEQUENCE;
                } else if (event->type == APP_EVENT_CHECK_FAILED && !matches) {
                    machine->level_validated = false;
                    machine->penalty_timer_started = false;
                    machine->state = STATE_FAILURE_RECOVERY;
                }
            }
            break;
        case STATE_REWARD_SEQUENCE:
            if (event->type == APP_EVENT_READ_FAILED && event->session_id == machine->session_id) {
                if (state_machine_stop_outputs(machine) != APP_OK) { state_machine_enter_fault(machine); return; }
                camera_transport_cancel(&machine->transport);
                response_line_reset(&machine->reply_line);
                machine->capture_ready = false;
                machine->retry_timer_started = false;
                machine->state = STATE_READ_FAILED;
                return;
            }
            if (event->type == APP_EVENT_OCR_READY && machine->target_valid &&
                machine->level_validated && event->session_id == machine->session_id &&
                store_text(machine, event->text)) {
                /* NOT IN CURRICULUM: approved pump_stop/L298N OFF path. The game loop switches UV off after writing the LCD. */
                pump_stop();
                camera_transport_cancel(&machine->transport);
                machine->state = STATE_TEXT_DISPLAYED;
            }
            break;
        case STATE_RESETTING:
            if (event->type == APP_EVENT_RESET_COMPLETE) {
                if (state_machine_stop_outputs(machine) != APP_OK) { state_machine_enter_fault(machine); return; }
                machine->state = STATE_WAITING_FOR_RFID;
            }
            break;
        case STATE_FAILURE_RECOVERY:
            /* Project 3: after the penalty drain, the Agent restarts fine-tuning
             * on the same card. Pumps stop before manual control returns. */
            if (event->type == APP_EVENT_PENALTY_COMPLETE &&
                event->session_id == machine->session_id && machine->target_valid) {
                if (state_machine_stop_outputs(machine) != APP_OK) { state_machine_enter_fault(machine); return; }
                machine->penalty_timer_started = false;
                machine->level_validated = false;
                machine->sensor_valid = false;
                machine->lcd_level_valid = false;
                machine->message_valid = false;
                machine->state = STATE_BALANCING;
            }
            break;
        case STATE_READ_FAILED:
            /* Project 3: the camera reads the code automatically, so a failed
             * read is retried with a fresh handshake for the same session. */
            if (event->type == APP_EVENT_READ_RETRY &&
                event->session_id == machine->session_id &&
                machine->target_valid && machine->level_validated) {
                if (state_machine_stop_outputs(machine) != APP_OK) { state_machine_enter_fault(machine); return; }
                camera_transport_cancel(&machine->transport);
                response_line_reset(&machine->reply_line);
                machine->reward_wait_started = false;
                machine->reward_wait_since = 0;
                machine->reward_announced = false;
                machine->uv_on_since = 0;
                machine->capture_ready = false;
                machine->retry_timer_started = false;
                machine->message_valid = false;
                machine->state = STATE_REWARD_SEQUENCE;
            }
            break;
        case STATE_TEXT_DISPLAYED:
            /* Final screen; Reset starts a new game. */
            break;
        default:
            state_machine_enter_fault(machine);
            break;
    }
}

SystemState state_machine_state(const StateMachine *machine) {
    return machine ? machine->state : STATE_FAULT;
}

AppStatus state_machine_stop_outputs(StateMachine *machine) {
    /* NOT IN CURRICULUM: Stage 2 approved pump_stop/L298N shutdown only. */
    pump_stop();
    machine->manual_command.direction = PUMP_STOP;
    machine->manual_command.speed_percent = 0;
    machine->reward_uv_on = false;
    if (machine->uv_ready) { return uv_led_set(false); }
    return APP_OK;
}
