#include "StateMachine.h"
#include <stddef.h>

static void clear_session(StateMachine *machine) {
    machine->target_level = 0;
    machine->target_valid = false;
    machine->level_validated = false;
    for (unsigned i = 0; i < sizeof machine->recognized_text; ++i) {
        machine->recognized_text[i] = '\0';
    }
}

static void enter_fault(StateMachine *machine) {
    clear_session(machine);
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
    machine->session_id = 0;
    clear_session(machine);
    machine->state = STATE_WAITING_FOR_RFID;
}

void state_machine_update(StateMachine *machine, const AppEvent *event) {
    if (machine == NULL || event == NULL) { return; }
    if (event->fault_requested || event->type == APP_EVENT_ERROR) {
        enter_fault(machine);
        return;
    }
    if (machine->state == STATE_FAULT) { return; }
    if (event->reset_requested || event->type == APP_EVENT_RESET) {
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
            if (event->type == APP_EVENT_SUBMIT && machine->target_valid) {
                machine->state = STATE_CHECKING;
            }
            break;
        case STATE_CHECKING:
            if (machine->target_valid && event->session_id == machine->session_id) {
                if (event->type == APP_EVENT_CHECK_PASSED) {
                    machine->level_validated = true;
                    machine->state = STATE_REWARD_SEQUENCE;
                } else if (event->type == APP_EVENT_CHECK_FAILED) {
                    machine->level_validated = false;
                    machine->state = STATE_FAILURE_RECOVERY;
                }
            }
            break;
        case STATE_REWARD_SEQUENCE:
            if (event->type == APP_EVENT_OCR_READY && machine->target_valid &&
                machine->level_validated && event->session_id == machine->session_id &&
                store_text(machine, event->text)) {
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
