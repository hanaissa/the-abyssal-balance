#include <stddef.h>
#include <stdio.h>
#include "StateMachine.h"

static unsigned checks, failures;

static void check(bool condition, const char *description) {
    ++checks;
    if (!condition) {
        ++failures;
        printf("FAIL: %s\n", description);
    }
}

static AppEvent make_event(AppEventType type, uint32_t session_id) {
    AppEvent event = {APP_EVENT_NONE, 0, NULL, 0, false, false, true, 625};
    event.type = type;
    event.session_id = session_id;
    return event;
}

static void send_event(StateMachine *machine, AppEventType type) {
    AppEvent event = make_event(type, machine->session_id);
    event.current_level = machine->target_level;
    state_machine_update(machine, &event);
}

static void load_target(StateMachine *machine, uint16_t target) {
    AppEvent event = make_event(APP_EVENT_RFID_AUTHORIZED, 0);
    event.target_level = target;
    state_machine_update(machine, &event);
}

static bool same_text(const char *first, const char *second) {
    unsigned i = 0;
    while (i < 33 && first[i] == second[i]) {
        if (first[i] == '\0') { return true; }
        ++i;
    }
    return false;
}

static void fixture(StateMachine *machine, SystemState state) {
    state_machine_init(machine);
    /* Synthetic test policy only; production has no configured tolerance. */
    check(state_machine_set_tolerance(machine, 0) == APP_OK, "test tolerance configured");
    machine->state = state;
    machine->session_id = 9;
    machine->sensor_valid = true;
    machine->current_level = 625;
    if (state == STATE_BALANCING || state == STATE_CHECKING ||
        state == STATE_FAILURE_RECOVERY || state == STATE_REWARD_SEQUENCE ||
        state == STATE_TEXT_DISPLAYED) {
        machine->target_level = 625;
        machine->target_valid = true;
    }
    machine->level_validated = state == STATE_REWARD_SEQUENCE ||
                               state == STATE_TEXT_DISPLAYED;
}

static void test_transition_table(void) {
    const SystemState states[] = {
        STATE_WAITING_FOR_RFID, STATE_BALANCING, STATE_CHECKING,
        STATE_FAILURE_RECOVERY, STATE_REWARD_SEQUENCE, STATE_RESETTING,
        STATE_FAULT, STATE_TEXT_DISPLAYED
    };
    const AppEventType types[] = {
        APP_EVENT_NONE, APP_EVENT_RFID_AUTHORIZED, APP_EVENT_SUBMIT,
        APP_EVENT_RESET, APP_EVENT_OCR_READY, APP_EVENT_ERROR,
        APP_EVENT_CHECK_PASSED, APP_EVENT_CHECK_FAILED, APP_EVENT_RESET_COMPLETE
    };
    /* Columns follow types[]; each row is an independent transition contract. */
    const SystemState expected[8][9] = {
        {STATE_WAITING_FOR_RFID, STATE_BALANCING, STATE_WAITING_FOR_RFID,
         STATE_RESETTING, STATE_WAITING_FOR_RFID, STATE_FAULT,
         STATE_WAITING_FOR_RFID, STATE_WAITING_FOR_RFID, STATE_WAITING_FOR_RFID},
        {STATE_BALANCING, STATE_BALANCING, STATE_CHECKING,
         STATE_RESETTING, STATE_BALANCING, STATE_FAULT,
         STATE_BALANCING, STATE_BALANCING, STATE_BALANCING},
        {STATE_CHECKING, STATE_CHECKING, STATE_CHECKING,
         STATE_RESETTING, STATE_CHECKING, STATE_FAULT,
         STATE_REWARD_SEQUENCE, STATE_FAILURE_RECOVERY, STATE_CHECKING},
        {STATE_FAILURE_RECOVERY, STATE_FAILURE_RECOVERY, STATE_FAILURE_RECOVERY,
         STATE_RESETTING, STATE_FAILURE_RECOVERY, STATE_FAULT,
         STATE_FAILURE_RECOVERY, STATE_FAILURE_RECOVERY, STATE_FAILURE_RECOVERY},
        {STATE_REWARD_SEQUENCE, STATE_REWARD_SEQUENCE, STATE_REWARD_SEQUENCE,
         STATE_RESETTING, STATE_TEXT_DISPLAYED, STATE_FAULT,
         STATE_REWARD_SEQUENCE, STATE_REWARD_SEQUENCE, STATE_REWARD_SEQUENCE},
        {STATE_RESETTING, STATE_RESETTING, STATE_RESETTING,
         STATE_RESETTING, STATE_RESETTING, STATE_FAULT,
         STATE_RESETTING, STATE_RESETTING, STATE_WAITING_FOR_RFID},
        {STATE_FAULT, STATE_FAULT, STATE_FAULT, STATE_FAULT, STATE_FAULT,
         STATE_FAULT, STATE_FAULT, STATE_FAULT, STATE_FAULT},
        {STATE_TEXT_DISPLAYED, STATE_TEXT_DISPLAYED, STATE_TEXT_DISPLAYED,
         STATE_RESETTING, STATE_TEXT_DISPLAYED, STATE_FAULT,
         STATE_TEXT_DISPLAYED, STATE_TEXT_DISPLAYED, STATE_TEXT_DISPLAYED}
    };

    for (unsigned i = 0; i < sizeof states / sizeof states[0]; ++i) {
        for (unsigned j = 0; j < sizeof types / sizeof types[0]; ++j) {
            StateMachine machine;
            fixture(&machine, states[i]);
            AppEvent event = make_event(types[j], machine.session_id);
            event.target_level = 750;
            event.text = "Ab c9";
            if (types[j] == APP_EVENT_CHECK_FAILED) { machine.current_level = 0; }
            state_machine_update(&machine, &event);
            if (state_machine_state(&machine) != expected[i][j]) {
                printf("Table row %u, column %u\n", i, j);
            }
            check(state_machine_state(&machine) == expected[i][j],
                  "legal/illegal state-event pair");

            fixture(&machine, states[i]);
            event.reset_requested = true;
            state_machine_update(&machine, &event);
            SystemState reset_state = STATE_RESETTING;
            if (states[i] == STATE_FAULT || types[j] == APP_EVENT_ERROR) {
                reset_state = STATE_FAULT;
            }
            check(machine.state == reset_state, "Reset precedes every normal event");
            check(!machine.target_valid && !machine.level_validated &&
                  machine.target_level == 0 && machine.recognized_text[0] == '\0',
                  "Reset/fault invalidates target, validation and text");

            fixture(&machine, states[i]);
            event.fault_requested = true;
            state_machine_update(&machine, &event);
            check(machine.state == STATE_FAULT, "fault wins simultaneous Reset/event");
            check(!machine.target_valid && !machine.level_validated &&
                  machine.recognized_text[0] == '\0', "fault clears gameplay data");
        }
    }
}

static void test_sessions(void) {
    StateMachine machine;
    state_machine_init(&machine);
    check(machine.state == STATE_WAITING_FOR_RFID && !machine.target_valid &&
          machine.session_id == 0, "initial session is inactive");
    check(state_machine_set_tolerance(&machine, 0) == APP_OK, "test exact-match policy");
    send_event(&machine, APP_EVENT_SUBMIT);
    send_event(&machine, APP_EVENT_CHECK_PASSED);
    send_event(&machine, APP_EVENT_OCR_READY);
    check(machine.state == STATE_WAITING_FOR_RFID, "no card means no checking/reward");
    load_target(&machine, 1850);
    load_target(&machine, 1001);
    check(machine.state == STATE_WAITING_FOR_RFID && !machine.target_valid,
          "out-of-range target is not accepted as calibrated units");
    load_target(&machine, 0);
    check(machine.state == STATE_BALANCING && machine.target_valid &&
          machine.target_level == 0, "zero is a valid calibrated target");
    uint32_t first_id = machine.session_id;
    load_target(&machine, 750);
    check(machine.session_id == first_id && machine.target_level == 0,
          "repeated RFID cannot replace the active target");
    AppEvent old_ocr = make_event(APP_EVENT_OCR_READY, first_id);
    old_ocr.text = "Old text";
    state_machine_update(&machine, &old_ocr);
    check(machine.state == STATE_BALANCING, "OCR cannot bypass Submit/check");
    AppEvent failed_submit = make_event(APP_EVENT_SUBMIT, machine.session_id);
    failed_submit.current_level = 500;
    state_machine_update(&machine, &failed_submit);
    send_event(&machine, APP_EVENT_SUBMIT);
    state_machine_update(&machine, &old_ocr);
    check(machine.state == STATE_CHECKING && !machine.level_validated,
          "held Submit and OCR do not validate a level");
    send_event(&machine, APP_EVENT_CHECK_FAILED);
    send_event(&machine, APP_EVENT_CHECK_PASSED);
    state_machine_update(&machine, &old_ocr);
    check(machine.state == STATE_FAILURE_RECOVERY && !machine.level_validated,
          "failed comparison cannot be overwritten by pass/OCR");

    send_event(&machine, APP_EVENT_RESET);
    state_machine_update(&machine, &old_ocr);
    send_event(&machine, APP_EVENT_SUBMIT);
    check(machine.state == STATE_RESETTING && !machine.target_valid,
          "Reset retires old session without automatic completion");
    send_event(&machine, APP_EVENT_RESET_COMPLETE);
    load_target(&machine, 1000);
    check(machine.session_id != first_id && machine.target_level == 1000,
          "second game has a distinct token without reinitializing");
    send_event(&machine, APP_EVENT_SUBMIT);
    AppEvent old_pass = make_event(APP_EVENT_CHECK_PASSED, first_id);
    state_machine_update(&machine, &old_pass);
    check(machine.state == STATE_CHECKING, "late check result from old game rejected");
    send_event(&machine, APP_EVENT_CHECK_PASSED);
    state_machine_update(&machine, &old_ocr);
    check(machine.state == STATE_REWARD_SEQUENCE && machine.recognized_text[0] == '\0',
          "late OCR cannot affect a new validated game");
    char text[] = "aB 09 Lower Upper";
    AppEvent ocr = make_event(APP_EVENT_OCR_READY, machine.session_id);
    ocr.text = text;
    state_machine_update(&machine, &ocr);
    check(machine.state == STATE_TEXT_DISPLAYED &&
          same_text(machine.recognized_text, text), "validated mixed-case OCR is stored");
    text[0] = 'X';
    check(machine.recognized_text[0] == 'a', "result owns its text buffer");
    ocr.text = "Replacement";
    state_machine_update(&machine, &ocr);
    check(machine.recognized_text[0] == 'a', "duplicate OCR cannot replace accepted text");
    send_event(&machine, APP_EVENT_RESET);
    for (unsigned i = 0; i < sizeof machine.recognized_text; ++i) {
        check(machine.recognized_text[i] == '\0', "Reset clears entire result buffer");
    }
    state_machine_update(&machine, &ocr);
    send_event(&machine, APP_EVENT_RESET_COMPLETE);
    state_machine_update(&machine, &ocr);
    check(machine.state == STATE_WAITING_FOR_RFID && machine.recognized_text[0] == '\0',
          "old success remains rejected after Reset completion");
}

static void test_boundaries(void) {
    StateMachine machine;
    fixture(&machine, STATE_REWARD_SEQUENCE);
    AppEvent event = make_event(APP_EVENT_OCR_READY, machine.session_id);
    const char *invalid_text[] = {NULL, "", "123456789012345678901234567890123"};
    for (unsigned i = 0; i < sizeof invalid_text / sizeof invalid_text[0]; ++i) {
        event.text = invalid_text[i];
        state_machine_update(&machine, &event);
        check(machine.state == STATE_REWARD_SEQUENCE && machine.recognized_text[0] == '\0',
              "NULL, empty and overlong OCR do not create a result");
    }
    event.text = "1234567890123456abcdefghijklmnop";
    machine.level_validated = false;
    state_machine_update(&machine, &event);
    check(machine.state == STATE_REWARD_SEQUENCE, "OCR requires successful validation flag");
    machine.level_validated = true;
    machine.target_valid = false;
    state_machine_update(&machine, &event);
    check(machine.state == STATE_REWARD_SEQUENCE, "OCR requires a valid target flag");
    machine.target_valid = true;
    state_machine_update(&machine, &event);
    check(machine.state == STATE_TEXT_DISPLAYED && machine.recognized_text[32] == '\0' &&
          same_text(machine.recognized_text, event.text), "32 characters fit with terminator");
    send_event(&machine, APP_EVENT_ERROR);
    check(machine.state == STATE_FAULT && machine.recognized_text[0] == '\0',
          "fault removes previously accepted text");
    send_event(&machine, APP_EVENT_RESET);
    send_event(&machine, APP_EVENT_RESET_COMPLETE);
    load_target(&machine, 500);
    check(machine.state == STATE_FAULT, "Reset cannot clear a latched fault");

    fixture(&machine, STATE_BALANCING);
    machine.target_valid = false;
    send_event(&machine, APP_EVENT_SUBMIT);
    check(machine.state == STATE_BALANCING, "Submit checks target validity explicitly");
    fixture(&machine, STATE_CHECKING);
    machine.target_valid = false;
    send_event(&machine, APP_EVENT_CHECK_PASSED);
    check(machine.state == STATE_CHECKING, "comparison cannot reward an invalid target");
    state_machine_init(&machine);
    machine.session_id = 0xfffffffeu;
    load_target(&machine, 500);
    check(machine.session_id == 0xffffffffu && machine.state == STATE_BALANCING,
          "last unique token can be issued");
    send_event(&machine, APP_EVENT_RESET);
    send_event(&machine, APP_EVENT_RESET_COMPLETE);
    load_target(&machine, 500);
    check(machine.state == STATE_FAULT && machine.session_id == 0xffffffffu,
          "token exhaustion faults instead of recycling a stale token");
    state_machine_init(&machine);
    event = make_event((AppEventType)99, 0);
    state_machine_update(&machine, &event);
    check(machine.state == STATE_WAITING_FOR_RFID, "unknown event has no transition");
    machine.state = (SystemState)99;
    state_machine_update(&machine, &event);
    check(machine.state == STATE_FAULT, "invalid state fails closed");
    state_machine_init(NULL);
    state_machine_update(NULL, &event);
    state_machine_update(&machine, NULL);
    check(state_machine_state(NULL) == STATE_FAULT && machine.state == STATE_FAULT,
          "NULL interfaces are safe");
}

static void test_submission_policy(void) {
    const uint16_t targets[] = {500,750,1000};
    for (unsigned i = 0; i < sizeof targets / sizeof targets[0]; ++i) {
        StateMachine machine;
        state_machine_init(&machine);
        load_target(&machine, targets[i]);
        AppEvent event = make_event(APP_EVENT_SUBMIT, machine.session_id);
        event.current_level = targets[i];
        state_machine_update(&machine, &event);
        check(machine.state == STATE_BALANCING && !machine.tolerance_configured,
              "no production tolerance default permits submission");
        /* Deliberately chosen synthetic boundary, not a project tolerance. */
        check(state_machine_set_tolerance(&machine, 4) == APP_OK, "test policy is explicit");
        event.sensor_valid = false;
        state_machine_update(&machine, &event);
        check(machine.state == STATE_BALANCING, "failed sensor blocks Submit");
        event.sensor_valid = true;
        event.current_level = 1001;
        state_machine_update(&machine, &event);
        check(machine.state == STATE_BALANCING, "uncalibrated/out-of-scale reading blocks Submit");
        event.current_level = targets[i] - 4;
        state_machine_update(&machine, &event);
        check(machine.state == STATE_CHECKING && machine.current_level == targets[i] - 4,
              "valid Submit freezes its calibrated measurement");
        check(state_machine_set_tolerance(&machine, 0) == APP_NOT_READY &&
              machine.submission_tolerance == 4, "comparison policy cannot change during checking");
        send_event(&machine, APP_EVENT_CHECK_FAILED);
        check(machine.state == STATE_CHECKING, "incorrect failure event is ignored");
        send_event(&machine, APP_EVENT_CHECK_PASSED);
        check(machine.state == STATE_REWARD_SEQUENCE && machine.level_validated,
              "inclusive configured tolerance boundary succeeds");

        state_machine_init(&machine);
        load_target(&machine, targets[i]);
        check(state_machine_set_tolerance(&machine, 4) == APP_OK, "second synthetic policy");
        event = make_event(APP_EVENT_SUBMIT, machine.session_id);
        event.current_level = targets[i] - 5;
        state_machine_update(&machine, &event);
        send_event(&machine, APP_EVENT_CHECK_PASSED);
        check(machine.state == STATE_CHECKING && !machine.level_validated,
              "forged pass cannot override an out-of-tolerance snapshot");
        send_event(&machine, APP_EVENT_CHECK_FAILED);
        check(machine.state == STATE_FAILURE_RECOVERY, "failed comparison performs no automatic recovery");

        state_machine_init(&machine);
        load_target(&machine, targets[i]);
        check(state_machine_set_tolerance(&machine, 0) == APP_OK, "explicit exact-match policy");
        event = make_event(APP_EVENT_SUBMIT, machine.session_id);
        event.current_level = targets[i];
        event.reset_requested = true;
        state_machine_update(&machine, &event);
        check(machine.state == STATE_RESETTING && !machine.target_valid && !machine.sensor_valid,
              "Reset defeats an otherwise valid submission");
    }
    StateMachine machine;
    state_machine_init(&machine);
    check(state_machine_set_tolerance(NULL, 0) == APP_ERROR, "NULL tolerance configuration");
    check(state_machine_set_tolerance(&machine, 1001) == APP_ERROR &&
          !machine.tolerance_configured, "invalid tolerance does not silently configure policy");
}

int main(void) {
    test_transition_table();
    test_sessions();
    test_boundaries();
    test_submission_policy();
    printf("State machine: %u checks, %u failures (72 state/event pairs).\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
