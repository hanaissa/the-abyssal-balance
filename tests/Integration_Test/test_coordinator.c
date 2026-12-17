#include <stddef.h>
#include <stdio.h>
#include "StateMachine.h"
#include "WaterLevel.h"
#include "AppConfig.h"
#include "mock_drivers.h"
/* NOT IN CURRICULUM: test existing approved CRC against real production reply validation. */
#include "../../camera_preview/crc32.h"

static unsigned checks, failures;

static void check(bool condition, const char *message) {
    ++checks;
    if (!condition) { ++failures; printf("FAIL: %s\n", message); }
}

static bool starts_with(const char *text, const char *prefix) {
    unsigned i = 0;
    while (prefix[i] != '\0') {
        if (text[i] != prefix[i]) { return false; }
        ++i;
    }
    return true;
}

static bool row_equals(const char row[17], const char *text) {
    unsigned i = 0;
    while (i < 16 && text[i] != '\0') {
        if (row[i] != text[i]) { return false; }
        ++i;
    }
    while (i < 16) {
        if (row[i] != ' ') { return false; }
        ++i;
    }
    return row[16] == '\0';
}

static void outputs_off(void) {
    MockHardware *hardware = mock_hardware();
    check(!hardware->pump_active, "pumps are OFF in neutral and non-balancing states");
    check(!hardware->uv_on && hardware->uv_on_calls == 0,
          "UV is initialized inactive and never enabled");
}

static void boot(StateMachine *machine) {
    mock_hardware_reset();
    state_machine_init(machine);
    state_machine_start(machine);
    MockHardware *hardware = mock_hardware();
    check(machine->started && machine->state == STATE_WAITING_FOR_RFID,
          "coordinator initializes and waits for a card");
    check(hardware->pump_inits == 1 && hardware->stops > 0 && hardware->lcd_inits == 1,
          "startup initializes stopped outputs and LCD");
    check(machine->tolerance_configured && machine->submission_tolerance == WATER_LEVEL_TOLERANCE &&
          WATER_LEVEL_TOLERANCE == 25u, "startup uses the configured 25-unit submission tolerance");
    check(hardware->water_reads == 0 && hardware->pot_reads == 0,
          "startup does not invent sensor readings");
    state_machine_start(machine);
    check(hardware->pump_inits == 1 && hardware->lcd_inits == 1, "startup is idempotent");
    check(hardware->camera_inits == 0, "production does not initialize a Pico camera");
    outputs_off();
}

static void tap(StateMachine *machine, uint16_t target, uint16_t raw) {
    MockHardware *hardware = mock_hardware();
    hardware->card_status = APP_OK;
    hardware->target_status = APP_OK;
    hardware->target = target;
    hardware->water_raw = raw;
    state_machine_poll(machine);
}

/* Legacy scenarios assert the final outcome; advance the mock clock through
 * checking. The dedicated window test below polls each phase explicitly. */
static void poll_through_checking(StateMachine *machine) {
    state_machine_poll(machine);
    for (unsigned i = 0; i < 20 && machine->state == STATE_CHECKING; ++i) {
        mock_hardware()->now += 250000u;
        state_machine_poll(machine);
    }
}

/* Submit check: wait 2 s for the water to calm, read every 0.5 s, judge as
 * soon as the last 3 levels agree within 8 units, else "Reading unstable"
 * at 8 s. Test table: 1913 -> 500, 2062 -> 750 (about 1.7 units per count). */
static void test_submit_window(void) {
    static const struct {
        uint16_t target, start_raw;
        uint16_t raw[13];
        unsigned count, judged_after;   /* judged_after 0: never settles */
        uint16_t level;
        SystemState result;
        const char *row;
    } runs[] = {
        /* Steady mismatch: judged on the third reading, using the latest one. */
        {500, 1913, {2061, 2063, 2062}, 3, 3, 750, STATE_FAILURE_RECOVERY, "Level: 750"},
        /* Steady match. */
        {500, 2062, {1912, 1914, 1913}, 3, 3, 500, STATE_REWARD_SEQUENCE, "Level: 500"},
        /* Measured shape: rises after the pumps stop, then holds. Judged only
         * once settled (levels 579, 621, 638, 646, 648, 648). */
        {500, 1913, {1960, 1985, 1995, 2000, 2001, 2001}, 6, 6, 648,
         STATE_FAILURE_RECOVERY, "Level: 648"},
        /* Keeps moving about 17 units per reading: never judged. */
        {500, 1913, {1913, 1923, 1933, 1943, 1953, 1963, 1973, 1983, 1993, 2003, 2013, 2023, 2033},
         13, 0, 0, STATE_CHECKING, "Reading unstable"},
    };
    for (unsigned run = 0; run < sizeof runs / sizeof runs[0]; ++run) {
        StateMachine machine;
        boot(&machine);
        tap(&machine, runs[run].target, runs[run].start_raw);
        MockHardware *hardware = mock_hardware();
        unsigned reads = hardware->water_reads;
        unsigned movements = hardware->movement_calls;
        hardware->pot_raw = 4095;
        hardware->submit = true;
        state_machine_poll(&machine);
        check(machine.state == STATE_CHECKING && !machine.sensor_valid &&
              hardware->water_reads == reads && !hardware->pump_active,
              "Submit discards the pre-stop result and starts checking without acquiring yet");
        hardware->now += 1999999u;
        state_machine_poll(&machine);
        check(hardware->water_reads > reads && machine.check_samples == 0,
              "the sensor keeps being read during the 2 s settle time, but nothing is judged");
        ++hardware->now;
        unsigned taken = 0;
        for (unsigned i = 0; i < runs[run].count; ++i) {
            hardware->water_raw = runs[run].raw[i];
            unsigned before = machine.check_samples;
            state_machine_poll(&machine);
            if (machine.check_samples != before || machine.state != STATE_CHECKING) { ++taken; }
            if (machine.state != STATE_CHECKING || machine.check_retry) { break; }
            hardware->now += 500000u;
        }
        check(hardware->movement_calls == movements && hardware->unpowered_water_reads == 0 &&
              !hardware->pump_active && !hardware->uv_on, "check readings run with outputs off");
        if (runs[run].judged_after) {
            check(taken == runs[run].judged_after,
                  "Submit is judged as soon as the last 3 readings agree");
            check(machine.state == runs[run].result && machine.current_level == runs[run].level &&
                  row_equals(hardware->first, runs[run].row),
                  "settled match or mismatch judges and shows the latest reading");
        } else {
            check(taken == 12 && machine.state == STATE_CHECKING && machine.check_retry &&
                  row_equals(hardware->first, "Reading unstable") &&
                  row_equals(hardware->second, "Try again") && !machine.level_validated,
                  "a reading that keeps moving for 8 s gives retry feedback without a game result");
            hardware->now += 1000000u;
            state_machine_poll(&machine);
            check(machine.state == STATE_BALANCING && machine.target_valid && !machine.sensor_valid &&
                  !hardware->pump_active, "retry returns to balancing with the same RFID target");
        }
    }
    StateMachine machine;
    boot(&machine);
    tap(&machine, 500, 1913);
    MockHardware *hardware = mock_hardware();
    hardware->submit = true;
    state_machine_poll(&machine);
    hardware->now += 8000000u;
    state_machine_poll(&machine);
    check(row_equals(hardware->first, "Reading unstable") && !machine.level_validated,
          "expired acquisition window with insufficient samples cannot judge Submit");
    hardware->reset = true;
    state_machine_poll(&machine);
    check(machine.state == STATE_RESETTING && !machine.target_valid && !hardware->pump_active,
          "Reset interrupts the retry message before balancing resumes");

    boot(&machine);
    tap(&machine, 500, 1913);
    hardware = mock_hardware();
    hardware->submit = true;
    state_machine_poll(&machine);
    hardware->now += 2000000u;
    hardware->reset_during_water = true;
    state_machine_poll(&machine);
    check(machine.state == STATE_RESETTING && !machine.target_valid && !hardware->pump_active &&
          !hardware->uv_on && machine.check_samples == 0,
          "Reset cancels a fresh batch during checking and clears its state");
}

static void test_lcd_reversal(void) {
    StateMachine machine;
    boot(&machine);
    tap(&machine, 750, 2062);
    MockHardware *hardware = mock_hardware();
    check(hardware->displayed_current == 750, "LCD starts from the first valid measurement");

    /* Linear placeholder table: 1913 -> 500, 1973 -> 601, 1977 -> 607. */
    const uint16_t samples[] = {1913, 1913, 1973, 1913, 1973, 1977, 1913, 1977, 1913, 1913, 1913};
    const uint16_t expected[] = {750, 500, 500, 500, 500, 607, 607, 607, 607, 607, 500};
    for (unsigned i = 0; i < sizeof samples / sizeof samples[0]; ++i) {
        hardware->now += i == 9 ? 1500001u : 1072000u;
        hardware->water_raw = samples[i];
        state_machine_poll(&machine);
        check(hardware->displayed_current == expected[i],
              "LCD ignores isolated reversals, confirms sustained movement, and expires old candidates");
        if (i == 2) {
            check(machine.current_level == 601 && machine.target_level == 750,
                  "LCD filtering leaves the measured level and RFID target intact");
        }
    }

    AppEvent event = {APP_EVENT_RESET, 0, NULL, machine.session_id, false, false, false, 0};
    state_machine_update(&machine, &event);
    event.type = APP_EVENT_RESET_COMPLETE;
    state_machine_update(&machine, &event);
    tap(&machine, 1000, 1973);
    check(hardware->displayed_current == 601, "new round displays its first sample immediately");

    boot(&machine);
    tap(&machine, 500, 2062);
    hardware = mock_hardware();
    const uint16_t logged[] = {2014, 2022, 2026, 1913, 1973, 1913};
    for (unsigned i = 0; i < sizeof logged / sizeof logged[0]; ++i) {
        hardware->now += 1072000u;
        hardware->water_raw = logged[i];
        state_machine_poll(&machine);
        check(hardware->displayed_current != 601, "the surrounding trace does not confirm the 601 spike");
    }
}

#define state_machine_poll poll_through_checking

static void press_submit(StateMachine *machine) {
    MockHardware *hardware = mock_hardware();
    hardware->submit = false;
    state_machine_poll(machine);
    hardware->submit = true;
    state_machine_poll(machine);
}

static void test_targets_and_knob(void) {
    const uint16_t targets[] = {500,750,1000};
    const uint16_t samples[] = {1913,2062,2322};
    for (unsigned i = 0; i < 3; ++i) {
        StateMachine machine;
        boot(&machine);
        MockHardware *hardware = mock_hardware();
        tap(&machine, targets[i], samples[i]);
        check(machine.state == STATE_BALANCING && machine.target_valid &&
              machine.target_level == targets[i], "card target remains 500/750/1000 without ADC conversion");
        check(machine.sensor_valid && machine.current_level == targets[i] &&
              hardware->displayed_target == targets[i] && hardware->displayed_current == targets[i],
              "LCD receives calibrated current and unchanged card target");
        /* One steady-rhythm reading while waiting for the card, one balancing
         * reading (host tests disable the 250 ms reuse, so both are fresh). */
        check(hardware->water_reads == 2 * WATER_SENSOR_SAMPLES && hardware->pot_reads == 1 &&
              hardware->unpowered_water_reads == 0 && !hardware->water_powered,
              "real sensor and knob drivers select their separate ADC channels");
        machine.tolerance_configured = false;
        hardware->submit = true;
        state_machine_poll(&machine);
        check(machine.state == STATE_BALANCING && !machine.tolerance_configured &&
              starts_with(hardware->first, "Target:") && starts_with(hardware->second, "Current:"),
              "unconfigured tolerance skips Submit and retains the balancing display");
        hardware->submit = false;
        state_machine_poll(&machine);
        check(state_machine_set_tolerance(&machine, 0) == APP_OK,
              "synthetic exact-match tolerance is explicitly configured by the test");
        hardware->water_raw = 1913;
        hardware->pot_raw = 0;
        state_machine_poll(&machine);
        check(machine.manual_command.direction == PUMP_DRAIN && machine.manual_command.speed_percent == 100,
              "existing potentiometer mapping reports drain at the low endpoint");
        hardware->pot_raw = 4095;
        state_machine_poll(&machine);
        check(machine.manual_command.direction == PUMP_FILL && machine.manual_command.speed_percent == 100,
              "existing potentiometer mapping reports fill at the high endpoint");
        hardware->pot_raw = 2048;
        state_machine_poll(&machine);
        check(machine.manual_command.direction == PUMP_STOP && machine.manual_command.speed_percent == 0,
              "existing potentiometer neutral band reports stop");
        unsigned reads = hardware->target_reads;
        hardware->card_status = APP_OK;
        hardware->target = 123;
        state_machine_poll(&machine);
        check(hardware->target_reads == reads && machine.target_level == targets[i],
              "repeated cards cannot overwrite an active balancing session");
        hardware->water_raw = samples[i];
        press_submit(&machine);
        check(machine.state == STATE_REWARD_SEQUENCE && machine.level_validated,
              "valid target and calibrated reading can pass an explicitly configured comparison");
        state_machine_poll(&machine);
        outputs_off();
    }
}

static void test_submission_boundaries(void) {
    /* Test-only non-identity mapping: raw = 100 + 2 * calibrated level.
     * A 25-unit accepted difference is 50 ADC counts, so comparing raw ADC
     * against the submission tolerance would fail these boundary checks. */
    const uint16_t points[4] = {100, 1100, 1600, 2100};
    const struct { uint16_t target, current; bool accepted; } cases[] = {
        {0,0,true}, {0,25,true}, {0,26,false},
        {500,474,false}, {500,475,true}, {500,500,true},
        {500,525,true}, {500,526,false},
        {750,724,false}, {750,725,true}, {750,775,true}, {750,776,false},
        {1000,974,false}, {1000,975,true}, {1000,1000,true}
    };
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        StateMachine machine;
        boot(&machine);
        check(water_level_set_calibration(points) == APP_OK,
              "boundary test configures only its synthetic ADC mapping");
        tap(&machine, cases[i].target, (uint16_t)(100 + 2 * cases[i].target));
        MockHardware *hardware = mock_hardware();
        hardware->water_raw = (uint16_t)(100 + 2 * cases[i].current);
        press_submit(&machine);
        check(machine.current_level == cases[i].current,
              "submission compares calibrated levels, not raw ADC counts");
        check(machine.level_validated == cases[i].accepted &&
              machine.state == (cases[i].accepted ? STATE_REWARD_SEQUENCE : STATE_FAILURE_RECOVERY),
              "inclusive +/-25 passes and +/-26 fails, including scale endpoints");
        check(!hardware->pump_active, "boundary submission stops pumps");
    }
}

static void test_invalid_cards_and_initialization(void) {
    const AppStatus target_statuses[] = {APP_NOT_READY,APP_UNSUPPORTED,APP_OK};
    for (unsigned i = 0; i < 3; ++i) {
        StateMachine machine;
        boot(&machine);
        MockHardware *hardware = mock_hardware();
        hardware->card_status = APP_OK;
        hardware->target_status = target_statuses[i];
        hardware->target = 1001;
        state_machine_poll(&machine);
        check(machine.state == STATE_WAITING_FOR_RFID && !machine.target_valid &&
              !machine.sensor_valid && starts_with(hardware->first,"Invalid card"),
              "malformed, unsupported and out-of-range cards cannot start balancing");
        tap(&machine, 500, 1913);
        check(machine.state == STATE_BALANCING, "a later valid card works after rejection");
        outputs_off();
    }
    for (unsigned i = 0; i < 3; ++i) {
        mock_hardware_reset();
        MockHardware *hardware = mock_hardware();
        if (i == 0) { hardware->pump_init_status = APP_ERROR; }
        if (i == 1) { hardware->rfid_init_status = APP_ERROR; }
        if (i == 2) { hardware->lcd_init_status = APP_ERROR; }
        StateMachine machine;
        state_machine_init(&machine);
        state_machine_start(&machine);
        check(machine.state == STATE_FAULT && !machine.started,
              "required initialization failure enters a safe fault");
        state_machine_poll(&machine);
        outputs_off();
    }
}

static void test_failures(void) {
    for (unsigned i = 0; i < 4; ++i) {
        StateMachine machine;
        boot(&machine);
        tap(&machine,750,2062);
        check(state_machine_set_tolerance(&machine,0) == APP_OK,"explicit synthetic tolerance");
        MockHardware *hardware = mock_hardware();
        /* The knob is a balancing input and is deliberately not read during checking. */
        hardware->submit = i != 2;
        if (i == 0) { hardware->water_raw = 4096; }
        if (i == 1) { water_level_clear_calibration(); }
        if (i == 2) { hardware->pot_raw = 4096; }
        if (i == 3) { hardware->lcd_write_status = APP_ERROR; }
        unsigned stops = hardware->stops;
        state_machine_poll(&machine);
        check(machine.state == STATE_FAULT && !machine.target_valid && !machine.sensor_valid &&
              !machine.level_validated, "sensor/calibration/LCD failure in Submit or a balancing knob failure latches fault");
        check(i == 3 ? (!machine.lcd_ready && !hardware->pump_active) : hardware->stops_at_last_display > stops,
              "fault reporting stops outputs and never retries a failed LCD");
        hardware->reset = true;
        state_machine_poll(&machine);
        check(machine.state == STATE_FAULT, "Reset cannot clear a latched hardware fault");
        outputs_off();
    }
    for (unsigned i = 0; i < 2; ++i) {
        StateMachine machine;
        boot(&machine);
        MockHardware *hardware = mock_hardware();
        if (i == 0) { hardware->card_status = APP_ERROR; hardware->reset_during_card = true; }
        else { hardware->card_status = APP_OK; hardware->target_status = APP_ERROR; hardware->reset_during_target = true; }
        state_machine_poll(&machine);
        check(machine.state == STATE_FAULT, "RFID fault wins simultaneous Reset");
        outputs_off();
    }
}

static void test_reset_and_sessions(void) {
    StateMachine machine;
    boot(&machine);
    MockHardware *hardware = mock_hardware();
    hardware->card_status = APP_OK;
    hardware->submit = hardware->reset = true;
    state_machine_poll(&machine);
    check(machine.state == STATE_RESETTING && hardware->card_polls == 0 && !machine.target_valid,
          "Reset precedes both Submit and card polling");
    unsigned messages = hardware->message_writes;
    for (unsigned i = 0; i < 4; ++i) { state_machine_poll(&machine); }
    check(hardware->message_writes == messages, "held Reset does not repeat transitions/messages");
    hardware->submit = hardware->reset = false;
    state_machine_poll(&machine);
    check(machine.state == STATE_RESETTING, "Reset release does not fabricate drain completion");

    for (unsigned i = 0; i < 4; ++i) {
        boot(&machine);
        hardware = mock_hardware();
        if (i < 2) {
            hardware->card_status = APP_OK;
            hardware->target = 500;
            hardware->reset_during_card = i == 0;
            hardware->reset_during_target = i == 1;
        } else {
            tap(&machine,500,1913);
            check(state_machine_set_tolerance(&machine,0) == APP_OK,"explicit reset test policy");
            hardware->submit = true;
            hardware->reset_during_water = i == 2;
            hardware->reset_during_lcd = i == 3;
        }
        state_machine_poll(&machine);
        check(machine.state == STATE_RESETTING && !machine.target_valid && !machine.level_validated,
              "Reset observed during driver work cancels the ordinary event");
        outputs_off();
    }

    boot(&machine);
    tap(&machine,750,1913);
    hardware = mock_hardware();
    check(state_machine_set_tolerance(&machine,0) == APP_OK,"explicit failure test policy");
    press_submit(&machine);
    check(machine.state == STATE_FAILURE_RECOVERY && !machine.level_validated,
          "mismatch enters recovery without operating a pump");
    state_machine_poll(&machine);
    check(machine.state == STATE_FAILURE_RECOVERY,"penalty lasts until its time has elapsed");
    uint32_t old_session = machine.session_id;
    hardware->reset = true;
    state_machine_poll(&machine);
    hardware->reset = hardware->submit = false;
    state_machine_poll(&machine);
    /* Model externally verified recovery/release; no physical drain is implied. */
    AppEvent complete = {APP_EVENT_RESET_COMPLETE,0,NULL,0,false,false,false,0};
    state_machine_update(&machine,&complete);
    tap(&machine,1000,2322);
    check(machine.state == STATE_BALANCING && machine.session_id != old_session &&
          machine.current_level == 1000, "two games can run without reinitializing the Pico");
    outputs_off();

    boot(&machine);
    hardware = mock_hardware();
    check(state_machine_set_tolerance(&machine,0) == APP_OK,"explicit held-button test policy");
    hardware->submit = true;
    tap(&machine,500,1913);
    state_machine_poll(&machine);
    check(machine.state == STATE_BALANCING,"Submit held before card load cannot auto-submit the new game");
    press_submit(&machine);
    check(machine.state == STATE_REWARD_SEQUENCE,"release and new Submit press can submit");
    outputs_off();
}

static void test_lcd_feedback(void) {
    StateMachine machine;
    boot(&machine);
    machine.tolerance_configured = false;
    tap(&machine,750,2062);
    MockHardware *hardware = mock_hardware();
    press_submit(&machine);
    check(machine.state == STATE_BALANCING && !machine.level_validated &&
          starts_with(hardware->first,"Target:") && starts_with(hardware->second,"Current:"),
          "missing tolerance keeps levels visible and never claims a submission result");
    unsigned messages = hardware->message_writes, levels = hardware->level_writes;
    hardware->water_raw = 1913;
    for (unsigned i = 0; i < 5; ++i) { state_machine_poll(&machine); }
    check(machine.current_level == 500 && hardware->message_writes == messages &&
          hardware->level_writes == levels + 5 && hardware->displayed_target == 750 &&
          hardware->displayed_current == 500 && !machine.level_validated &&
          starts_with(hardware->first,"Target:") && starts_with(hardware->second,"Current:"),
          "level updates continue with no configuration text or comparison result");
    levels = hardware->level_writes;
    check(state_machine_set_tolerance(&machine,0) == APP_OK,"explicit feedback test tolerance");
    hardware->submit = false;
    state_machine_poll(&machine);
    check(hardware->level_writes == levels + 1 && hardware->displayed_target == 750 &&
          hardware->displayed_current == 500 && starts_with(hardware->first,"Target:") &&
          starts_with(hardware->second,"Current:"), "balancing level display continues after configuration");
    hardware->water_raw = 2062;
    hardware->submit = true;
    state_machine_poll(&machine);
    check(machine.state == STATE_REWARD_SEQUENCE && machine.current_level == 750 &&
          row_equals(hardware->first,"Level: 750") && row_equals(hardware->second,"Reading code..."),
          "correct submission shows the submitted level reading (Project 3)");
    messages = hardware->message_writes;
    levels = hardware->level_writes;
    for (unsigned i = 0; i < 20; ++i) { state_machine_poll(&machine); }
    check(hardware->message_writes == messages && hardware->level_writes == levels &&
          row_equals(hardware->second,"Reading code..."), "correct feedback survives ordinary polling");
    hardware->reset = true;
    state_machine_poll(&machine);
    check(machine.state == STATE_RESETTING && row_equals(hardware->first,"Resetting...") &&
          row_equals(hardware->second,""), "Reset immediately replaces feedback and clears row two");
    outputs_off();

    boot(&machine);
    tap(&machine,750,1913);
    hardware = mock_hardware();
    check(state_machine_set_tolerance(&machine,0) == APP_OK,"explicit mismatch test tolerance");
    press_submit(&machine);
    check(machine.state == STATE_FAILURE_RECOVERY && row_equals(hardware->first,"Level: 500") &&
          row_equals(hardware->second,"Failed. Draining"), "incorrect submission shows level and failure");
    messages = hardware->message_writes;
    for (unsigned i = 0; i < 20; ++i) { state_machine_poll(&machine); }
    check(machine.state == STATE_FAILURE_RECOVERY && hardware->message_writes == messages &&
          row_equals(hardware->second,"Failed. Draining"),
          "failure feedback is written once and stays during the penalty");
    hardware->reset = true;
    state_machine_poll(&machine);
    check(row_equals(hardware->first,"Resetting...") && row_equals(hardware->second,""),
          "Reset clears incorrect feedback");
    outputs_off();

    boot(&machine);
    tap(&machine,500,1913);
    hardware = mock_hardware();
    check(state_machine_set_tolerance(&machine,0) == APP_OK,"explicit invalid-sensor test tolerance");
    hardware->water_raw = 4096;
    hardware->submit = true;
    state_machine_poll(&machine);
    check(machine.state == STATE_FAULT && !machine.level_validated &&
          row_equals(hardware->first,"Sensor error") && row_equals(hardware->second,""),
          "invalid sensor data produces an error, never a submission result");
    outputs_off();

    boot(&machine);
    tap(&machine,500,1913);
    hardware = mock_hardware();
    check(state_machine_set_tolerance(&machine,0) == APP_OK,"explicit simultaneous-button test tolerance");
    hardware->submit = true;
    hardware->reset_during_debounce = true;
    hardware->reset_gpio_reads = 0;
    unsigned water_reads = hardware->water_reads;
    state_machine_poll(&machine);
    check(machine.state == STATE_RESETTING && !machine.level_validated &&
          hardware->water_reads == water_reads && row_equals(hardware->first,"Resetting..."),
          "debounced Reset survives release before the raw recheck and defeats Submit");
    outputs_off();
}

static void test_ocr_display_policy(void) {
    const char *texts[] = {"AbCd 0123456789Xyz 9876543210 AB", "aB 09"};
    for (unsigned i = 0; i < 2; ++i) {
        StateMachine machine;
        boot(&machine);
        tap(&machine,500,1913);
        check(state_machine_set_tolerance(&machine,0) == APP_OK,"explicit OCR display test tolerance");
        press_submit(&machine);
        MockHardware *hardware = mock_hardware();
        AppEvent ocr = {APP_EVENT_OCR_READY,0,texts[i],0,false,false,false,0};
        state_machine_update(&machine,&ocr);
        state_machine_poll(&machine);
        check(machine.state == STATE_REWARD_SEQUENCE && row_equals(hardware->second,"Reading code..."),
              "stale OCR cannot replace submission feedback");
        ocr.session_id = machine.session_id;
        state_machine_update(&machine,&ocr);
        state_machine_poll(&machine);
        if (i == 0) {
            check(row_equals(hardware->first,"AbCd 0123456789X") &&
                  row_equals(hardware->second,"yz 9876543210 AB"),
                  "32-character OCR uses both rows with mixed case, digits, spaces and no labels");
        } else {
            check(row_equals(hardware->first,"Code Captured:") && row_equals(hardware->second,"aB 09"),
                  "short OCR is shown as Code Captured: <text> (Project 3)");
        }
        unsigned messages = hardware->message_writes;
        for (unsigned j = 0; j < 5; ++j) { state_machine_poll(&machine); }
        check(hardware->message_writes == messages, "OCR text remains stable without scrolling/redraw");
        hardware->reset = true;
        state_machine_poll(&machine);
        check(row_equals(hardware->first,"Resetting...") && row_equals(hardware->second,""),
              "Reset replaces OCR and clears old text");
        hardware->reset = hardware->submit = false;
        state_machine_poll(&machine);
        AppEvent complete = {APP_EVENT_RESET_COMPLETE,0,NULL,0,false,false,false,0};
        state_machine_update(&machine,&complete);
        state_machine_update(&machine,&ocr);
        state_machine_poll(&machine);
        check(machine.state == STATE_WAITING_FOR_RFID && row_equals(hardware->first,"Tap target card") &&
              row_equals(hardware->second,""), "verified recovery returns to waiting without stale OCR");
        outputs_off();
    }
}

static void clear_trace(MockHardware *hardware) {
    hardware->trace_count = 0;
    hardware->trace[0] = '\0';
}

static bool stop_before(const MockHardware *hardware, char operation) {
    bool stopped = false;
    for (unsigned i = 0; i < hardware->trace_count; ++i) {
        if (hardware->trace[i] == 'S') { stopped = true; }
        if (hardware->trace[i] == operation) { return stopped; }
    }
    return false;
}

static void powered(StateMachine *machine, bool fill) {
    boot(machine);
    MockHardware *hardware = mock_hardware();
    hardware->pot_raw = fill ? 4095 : 0;
    tap(machine, 500, 1913);
    check(machine->state == STATE_BALANCING && hardware->pump_active &&
          hardware->fill_active == fill && hardware->drain_active != fill,
          "valid target, sensor and knob authorize exactly one pump");
    clear_trace(hardware);
}

static void test_pump_limits_and_reset(void) {
    for (unsigned fill = 0; fill < 2; ++fill) {
        StateMachine machine;
        powered(&machine, fill != 0);
        MockHardware *hardware = mock_hardware();
        hardware->water_raw = fill ? 2322 : 24;
        unsigned calls = hardware->movement_calls;
        state_machine_poll(&machine);
        check(!hardware->pump_active && hardware->movement_calls == calls,
              "an active pump stops at its end limit");
        hardware->pot_raw = fill ? 0 : 4095;
        state_machine_poll(&machine);
        check(hardware->pump_active && hardware->drain_active == (fill != 0),
              "the opposite pump can move away from the end limit");
    }

    for (unsigned timeout = 0; timeout < 2; ++timeout) {
        StateMachine machine;
        powered(&machine, true);
        MockHardware *hardware = mock_hardware();
        hardware->reset = true;
        state_machine_poll(&machine);
        state_machine_poll(&machine);
        check(machine.state == STATE_RESETTING && !hardware->pump_active,
              "holding Reset keeps both pumps off");
        hardware->reset = false;
        state_machine_poll(&machine);
        check(machine.state == STATE_RESETTING && hardware->drain_active && !hardware->fill_active,
              "Reset release drains a nonempty tank");
        if (timeout) { hardware->now += 10000000u; }
        else { hardware->water_raw = 24; }
        state_machine_poll(&machine);
        check(!hardware->pump_active && machine.state == (timeout ? STATE_FAULT : STATE_WAITING_FOR_RFID),
              "Reset stops at empty or faults at the drain cutoff");
    }
}

static void test_manual_pump_safety(void) {
    for (unsigned direction = 0; direction < 2; ++direction) {
        StateMachine machine;
        powered(&machine, direction != 0);
        MockHardware *hardware = mock_hardware();
        unsigned stops = hardware->stops;
        for (unsigned i = 0; i < 3; ++i) { state_machine_poll(&machine); }
        check(hardware->pump_active && hardware->stops == stops &&
              hardware->active_water_reads > 0 && hardware->active_lcd_writes > 0 &&
              hardware->active_sleeps > 0,
              "unchanged commands remain powered through serviced work without OFF/ON pulses");
        check(!hardware->uv_on && !(hardware->fill_active && hardware->drain_active),
              "manual balancing never enables UV or both pumps");
        check(state_machine_set_tolerance(&machine,0) == APP_OK,"explicit powered submit tolerance");
        hardware->submit = true;
        clear_trace(hardware);
        state_machine_poll(&machine);
        check(machine.state == STATE_REWARD_SEQUENCE && !hardware->pump_active &&
              stop_before(hardware,'D') && stop_before(hardware,'W') && stop_before(hardware,'L'),
              "Submit stops before debounce, fresh sampling and feedback for either direction");
        unsigned calls = hardware->movement_calls;
        for (unsigned i = 0; i < 3; ++i) { state_machine_poll(&machine); }
        check(hardware->movement_calls == calls && !hardware->pump_active,
              "reward/OCR wait cannot restart pumps");

        powered(&machine, direction != 0);
        hardware = mock_hardware();
        hardware->submit = hardware->reset = true;
        state_machine_poll(&machine);
        check(machine.state == STATE_RESETTING && !hardware->pump_active &&
              stop_before(hardware,'L') && hardware->trace[0] == 'S',
              "Reset defeats Submit and stops before Reset feedback in either direction");
    }
    const uint16_t percentages[] = {44,45,55,56};
    const PumpDirection expected[] = {PUMP_DRAIN,PUMP_STOP,PUMP_STOP,PUMP_FILL};
    for (unsigned i = 0; i < 4; ++i) {
        StateMachine machine;
        boot(&machine);
        MockHardware *hardware = mock_hardware();
        hardware->pot_raw = (uint16_t)(((uint32_t)percentages[i] * 4095u + 99u) / 100u);
        tap(&machine,500,1913);
        check(hardware->applied.direction == expected[i] &&
              !(hardware->fill_active && hardware->drain_active),
              "real potentiometer driver preserves 44/45/55/56 percent boundaries");
    }
    for (unsigned failure = 0; failure < 5; ++failure) {
        StateMachine machine;
        powered(&machine,true);
        MockHardware *hardware = mock_hardware();
        if (failure == 0) { hardware->water_raw = 4096; }
        if (failure == 1) { hardware->pot_raw = 4096; }
        if (failure == 2) { hardware->pump_apply_status = APP_ERROR; }
        if (failure == 3) { machine.target_valid = false; }
        if (failure == 4) { hardware->lcd_write_status = APP_ERROR; }
        unsigned stops = hardware->stops;
        state_machine_poll(&machine);
        check(machine.state == STATE_FAULT && !hardware->pump_active &&
              (failure == 4 ? !machine.lcd_ready : hardware->stops_at_last_display > stops),
              "invalid sensor/knob/target, pump or LCD failure stops before fault feedback");
    }
    for (unsigned event_kind = 0; event_kind < 3; ++event_kind) {
        StateMachine machine;
        powered(&machine,false);
        MockHardware *hardware = mock_hardware();
        check(state_machine_set_tolerance(&machine,0) == APP_OK,"explicit direct-event tolerance");
        AppEvent event = {APP_EVENT_SUBMIT,0,NULL,0,false,false,true,500};
        event.session_id = machine.session_id;
        if (event_kind == 1) { event.type = APP_EVENT_RESET; }
        if (event_kind == 2) { event.type = APP_EVENT_ERROR; }
        state_machine_update(&machine,&event);
        check(!hardware->pump_active && hardware->trace[0] == 'S' &&
              machine.state != STATE_BALANCING,
              "direct Submit state exit, Reset and fault stop synchronously");
    }
    for (unsigned during = 0; during < 4; ++during) {
        StateMachine machine;
        powered(&machine,true);
        MockHardware *hardware = mock_hardware();
        if (during == 0) { hardware->reset_during_delay = true; }
        if (during == 1) { hardware->reset_during_water = true; }
        if (during == 2) { hardware->reset_during_lcd = true; }
        if (during == 3) { hardware->submit_during_delay = true; }
        unsigned calls = hardware->movement_calls;
        state_machine_poll(&machine);
        check(!hardware->pump_active && hardware->movement_calls == calls &&
              (during == 3 ? machine.state == STATE_BALANCING : machine.state == STATE_RESETTING),
              "serviced debounce, sample and LCD work stop/cancel on Reset; raw Submit stops before acceptance");
    }
    for (unsigned during = 0; during < 2; ++during) {
        StateMachine machine;
        powered(&machine,false);
        MockHardware *hardware = mock_hardware();
        if (during == 0) { hardware->submit_during_water = true; }
        else { hardware->submit_during_lcd = true; }
        unsigned calls = hardware->movement_calls;
        state_machine_poll(&machine);
        check(!hardware->pump_active && hardware->movement_calls == calls && machine.state == STATE_BALANCING,
              "raw Submit arriving during water/LCD work stops without using a pre-press comparison");
    }
    StateMachine mismatch;
    powered(&mismatch,true);
    MockHardware *mismatch_hardware = mock_hardware();
    check(state_machine_set_tolerance(&mismatch,0) == APP_OK,"explicit powered mismatch tolerance");
    mismatch_hardware->water_raw = 2062;
    mismatch_hardware->submit = true;
    state_machine_poll(&mismatch);
    check(mismatch.state == STATE_FAILURE_RECOVERY && !mismatch_hardware->pump_active &&
          mismatch.current_level == 750 && row_equals(mismatch_hardware->second,"Failed. Draining"),
          "powered Submit uses fresh sensor data and enters recovery with pumps OFF");
    StateMachine machine;
    powered(&machine,true);
    MockHardware *hardware = mock_hardware();
    machine.tolerance_configured = false;
    hardware->submit = true;
    clear_trace(hardware);
    state_machine_poll(&machine);
    check(machine.state == STATE_BALANCING && !machine.level_validated && !hardware->pump_active &&
          stop_before(hardware,'W') && starts_with(hardware->first,"Target:"),
          "unconfigured tolerance stops movement, keeps levels and makes no comparison");
    /* FAILURE_RECOVERY runs a bounded penalty drain: see test_failure_penalty. */
    const SystemState off_states[] = {STATE_WAITING_FOR_RFID,STATE_CHECKING,
        STATE_REWARD_SEQUENCE,STATE_FAULT,STATE_TEXT_DISPLAYED,STATE_READ_FAILED};
    for (unsigned i = 0; i < sizeof off_states / sizeof off_states[0]; ++i) {
        powered(&machine,true);
        hardware = mock_hardware();
        machine.state = off_states[i];
        unsigned calls = hardware->movement_calls;
        state_machine_poll(&machine);
        check(!hardware->pump_active && hardware->movement_calls == calls && hardware->trace[0] == 'S',
              "idle, checking, fault and reward states cannot run a pump");
    }
}

static void test_lcd_failure_priority(void) {
    for (unsigned outcome = 0; outcome < 3; ++outcome) {
        StateMachine machine;
        powered(&machine,true);
        MockHardware *hardware = mock_hardware();
        hardware->reset_during_lcd = outcome != 1;
        hardware->lcd_write_status = outcome == 0 ? APP_OK : APP_ERROR;
        unsigned messages = hardware->message_writes;
        state_machine_poll(&machine);
        check(machine.state == (outcome == 0 ? STATE_RESETTING : STATE_FAULT) &&
              !hardware->pump_active, "LCD hardware error takes priority over Reset; all outcomes stop pumps");
        check(outcome == 0 ? row_equals(hardware->first,"Resetting...") :
              (!machine.lcd_ready && hardware->message_writes == messages),
              "successful cancellation displays Reset; hardware failure triggers no further LCD calls");
        bool in_driver = false, ended = false, nested = false;
        for (unsigned i = 0; i < hardware->trace_count; ++i) {
            if (hardware->trace[i] == 'B') { in_driver = true; }
            else if (hardware->trace[i] == 'E') { in_driver = false; ended = true; }
            else if (hardware->trace[i] == 'L' && in_driver && i > 0 && hardware->trace[i-1] != 'B') {
                nested = true;
            }
        }
        check(ended && !in_driver && !nested, "serviced LCD operation returns before any Reset/fault reporting");
        unsigned writes = hardware->message_writes + hardware->level_writes;
        state_machine_poll(&machine);
        check(!hardware->pump_active && hardware->message_writes + hardware->level_writes == writes,
              "subsequent polls keep pumps OFF and do not retry established LCD failures");
    }
}

static void usb_line(const char *line) {
    MockHardware *hardware = mock_hardware();
    hardware->usb_position = hardware->usb_size = 0;
    while (line[hardware->usb_size] && hardware->usb_size < sizeof hardware->usb_input) {
        hardware->usb_input[hardware->usb_size] = line[hardware->usb_size];
        ++hardware->usb_size;
    }
}
static void start_reward(StateMachine *machine, bool configure) {
    boot(machine);
    if (configure) {
        check(state_machine_set_reward_budgets(machine,1000,1000,1000) == APP_OK,
              "test explicitly supplies synthetic budgets");
    } else {
        machine->reward_configured = false;
    }
    check(state_machine_set_tolerance(machine,0) == APP_OK,"explicit reward test tolerance");
    tap(machine,500,1913);
    press_submit(machine);
    check(machine->state == STATE_REWARD_SEQUENCE,"correct submission authorizes reward once");
}
static void arm_reward(StateMachine *machine) {
    MockHardware *hardware = mock_hardware();
    hardware->usb_connected = true;
    usb_line("SYNC1 0123456789ABCDEF\n"); state_machine_poll(machine);
    check(machine->transport.state == CAMERA_SYNCED,"production reuses synchronization");
    usb_line("ARM1 0123456789ABCDEF FEDCBA9876543210\n"); state_machine_poll(machine);
    usb_line("C FEDCBA9876543210\n"); state_machine_poll(machine);
}
static void reply_reward(StateMachine *machine, bool corrupt) {
    char prefix[100], line[120];
    const char *text = "AbCd 0123456789Xyz 9876543210 AB";
    int length = snprintf(prefix,sizeof prefix,"OCR1|FEDCBA9876543210|%08lX|OK|32|%s|",
        (unsigned long)machine->transport.frame_crc,text);
    uint32_t crc = image_crc32((const uint8_t *)prefix,(unsigned)length);
    snprintf(line,sizeof line,"%s%08lX\n",prefix,(unsigned long)(corrupt ? crc ^ 1u : crc));
    usb_line(line);
    state_machine_poll(machine);
}
static void test_production_reward(void) {
    StateMachine machine;
    start_reward(&machine,false);
    MockHardware *hardware = mock_hardware();
    hardware->usb_connected = true;
    usb_line("SYNC1 0123456789ABCDEF\n"); state_machine_poll(&machine);
    check(hardware->webcam_requests == 0 && !hardware->uv_on &&
          machine.transport.state == CAMERA_UNSYNCHRONIZED,
          "unconfigured reward stays pending with no webcam request or UV");
    for (unsigned failure = 0; failure < 7; ++failure) {
        start_reward(&machine,true); arm_reward(&machine);
        hardware = mock_hardware();
        check(hardware->uv_on && hardware->webcam_requests == 0 && !hardware->pump_active,
              "UV turns on before requesting laptop capture");
        for (unsigned i = 0; i < 3; ++i) { state_machine_poll(&machine); }
        check(hardware->webcam_requests == 0, "no capture request before UV readiness");
        if (failure == 1) { hardware->reset = true; }
        if (failure == 2) { hardware->reset_during_send = true; }
        if (failure == 3) { hardware->usb_write_failed = true; }
        check(state_machine_reward_ready(&machine,machine.session_id+1) == APP_NOT_READY,
              "stale readiness session is rejected");
        check(state_machine_reward_ready(&machine,machine.session_id) == APP_OK,
              "current readiness permits the webcam request");
        state_machine_poll(&machine);
        if (failure == 1 || failure == 2) {
            check(machine.state == STATE_RESETTING && !hardware->uv_on &&
                  machine.transport.state == CAMERA_UNSYNCHRONIZED,
                  "Reset before/during request cancels it and stops outputs");
        } else if (failure == 3) {
            check(machine.state == STATE_READ_FAILED && !hardware->uv_on,
                  "USB request write failure retries safely without invented text");
        } else {
            check(hardware->webcam_requests == 1 && hardware->sent_bytes == 25 &&
                  hardware->send_saw_uv && hardware->uv_on &&
                  machine.transport.state == CAMERA_AWAITING_OCR && machine.transport.frame_crc == 0,
                  "one text-only webcam request, no Pico image or frame CRC");
            check(starts_with(hardware->usb_output,"WEBCAM1 FEDCBA9876543210\n"),
                  "request carries the fresh synchronized ID");
            if (failure == 4) {
                char prefix[100], line[120];
                int size = snprintf(prefix,sizeof prefix,"OCR1|FEDCBA9876543210|00000000|FAIL|00||");
                snprintf(line,sizeof line,"%s%08lX\n",prefix,
                         (unsigned long)image_crc32((const uint8_t *)prefix,(unsigned)size));
                usb_line(line); state_machine_poll(&machine);
            } else {
                if (failure == 6) { hardware->lcd_write_status = APP_ERROR; }
                reply_reward(&machine,failure == 5);
            }
            check(machine.state == (failure == 4 || failure == 5 ? STATE_READ_FAILED :
                                    failure == 6 ? STATE_FAULT : STATE_TEXT_DISPLAYED),
                  "OCR failure/corruption retries; LCD failure faults; valid text displays");
            check(!hardware->uv_on && !hardware->pump_active, "OCR outcome stops outputs");
            if (failure == 0) {
                check(row_equals(hardware->first,"AbCd 0123456789X") &&
                      row_equals(hardware->second,"yz 9876543210 AB"),
                      "existing 32-character OCR LCD layout is preserved");
                state_machine_poll(&machine);
                check(hardware->webcam_requests == 1, "displayed OCR does not repeat capture");
            }
        }
    }
    start_reward(&machine,true); arm_reward(&machine);
    hardware = mock_hardware();
    check(state_machine_reward_ready(&machine,machine.session_id) == APP_OK,"OCR timeout readiness");
    state_machine_poll(&machine);
    hardware->now = 1000;
    state_machine_poll(&machine);
    check(machine.state == STATE_READ_FAILED && !hardware->uv_on,"OCR deadline preserved");

    start_reward(&machine,true); arm_reward(&machine);
    hardware = mock_hardware(); hardware->write_advance = 1000;
    check(state_machine_reward_ready(&machine,machine.session_id) == APP_OK,"write deadline readiness");
    state_machine_poll(&machine);
    check(machine.state == STATE_READ_FAILED && !hardware->uv_on,"request transfer deadline preserved");

    start_reward(&machine,true); arm_reward(&machine);
    check(state_machine_reward_ready(&machine,machine.session_id) == APP_OK,"stale reply readiness");
    state_machine_poll(&machine);
    usb_line("OCR1|0000000000000000|00000000|OK|03|Old|00000000\n");
    state_machine_poll(&machine);
    check(machine.state == STATE_READ_FAILED && !hardware->uv_on && machine.recognized_text[0] == 0,
          "stale reply cannot complete the webcam reward");

    start_reward(&machine,true);
    hardware = mock_hardware(); hardware->usb_connected = true;
    usb_line("SYNC1 0123456789ABCDEF\n"); state_machine_poll(&machine);
    hardware->now = 1000;
    state_machine_poll(&machine);
    check(machine.state == STATE_READ_FAILED && !hardware->uv_on,"handshake timeout preserved");

    start_reward(&machine,true); arm_reward(&machine);
    hardware = mock_hardware(); hardware->usb_connected = false;
    state_machine_poll(&machine);
    check(machine.state == STATE_READ_FAILED && !hardware->uv_on,"disconnect stops webcam reward");

    start_reward(&machine,true); arm_reward(&machine);
    check(state_machine_reward_ready(&machine,machine.session_id) == APP_OK,"first game readiness");
    state_machine_poll(&machine); reply_reward(&machine,false);
    uint32_t old_session = machine.session_id;
    hardware = mock_hardware(); hardware->reset = true; state_machine_poll(&machine);
    hardware->reset = hardware->submit = false; state_machine_poll(&machine);
    AppEvent complete = {APP_EVENT_RESET_COMPLETE,0,NULL,0,false,false,false,0};
    state_machine_update(&machine,&complete);
    tap(&machine,500,1913); press_submit(&machine);
    usb_line("SYNC1 1111222233334444\n"); state_machine_poll(&machine);
    usb_line("ARM1 1111222233334444 AAAABBBBCCCCDDDD\n"); state_machine_poll(&machine);
    usb_line("C AAAABBBBCCCCDDDD\n"); state_machine_poll(&machine);
    check(state_machine_reward_ready(&machine,old_session) == APP_NOT_READY,
          "second game rejects stale readiness");
    check(state_machine_reward_ready(&machine,machine.session_id) == APP_OK,"second game readiness");
    state_machine_poll(&machine);
    check(hardware->webcam_requests == 2 && machine.transport.state == CAMERA_AWAITING_OCR,
          "two games issue distinct webcam requests without reboot");
}

static void test_automatic_reward_timing(void) {
    StateMachine machine;
    start_reward(&machine, true);
    arm_reward(&machine);
    MockHardware *hardware = mock_hardware();
    hardware->now = machine.uv_on_since + 99999u;
    state_machine_poll(&machine);
    check(hardware->uv_on && hardware->webcam_requests == 0,
          "camera waits while the UV settles");
    hardware->now = machine.uv_on_since + 100000u;
    state_machine_poll(&machine);
    check(hardware->webcam_requests == 1 && hardware->uv_on,
          "webcam request is sent automatically after 100 ms");
    reply_reward(&machine, false);
    check(machine.state == STATE_TEXT_DISPLAYED && !hardware->uv_on,
          "displaying recognized text switches UV off without Reset");

    start_reward(&machine, true);
    arm_reward(&machine);
    hardware = mock_hardware();
    /* This is an independent assertion of the current 15-second policy. */
    hardware->now = machine.uv_on_since + 14999999u;
    state_machine_poll(&machine);
    check(hardware->uv_on && !hardware->pump_active && hardware->webcam_requests == 1,
          "UV session may still request the camera just before its cutoff");

    start_reward(&machine, true);
    arm_reward(&machine);
    hardware = mock_hardware();
    hardware->now = machine.uv_on_since + 15000000u;
    state_machine_poll(&machine);
    check(machine.state == STATE_READ_FAILED && !hardware->uv_on &&
          !hardware->pump_active && hardware->webcam_requests == 0,
          "an overdue UV session switches off without starting another driver call");
}

/* Project 3: "If case of FAILURE: the electrical pump quickly cycles water out,
 * forcing the Agent to restart the fine-tuning." */
static void test_failure_penalty(void) {
    StateMachine machine;
    boot(&machine);
    tap(&machine,750,2062);                 /* target 750, tank at 750 */
    MockHardware *hardware = mock_hardware();
    check(state_machine_set_tolerance(&machine,0) == APP_OK,"penalty test tolerance");
    hardware->water_raw = 1913;              /* tank at 500: wrong level */
    press_submit(&machine);
    uint32_t session = machine.session_id;
    check(machine.state == STATE_FAILURE_RECOVERY && !hardware->pump_active,
          "failed submission enters recovery with pumps stopped");
    hardware->submit = false;
    hardware->now = 1000;
    state_machine_poll(&machine);
    check(machine.state == STATE_FAILURE_RECOVERY && hardware->drain_active && !hardware->fill_active &&
          hardware->applied.direction == PUMP_DRAIN && hardware->applied.speed_percent == 100 &&
          row_equals(hardware->second,"Failed. Draining"),
          "failed Submit shows Failed. Draining and drains at 100% without filling");
    hardware->now = 1000 + 4999999;
    state_machine_poll(&machine);
    check(machine.state == STATE_FAILURE_RECOVERY && hardware->drain_active,
          "failed-Submit drain continues until 5 s have elapsed");
    hardware->now = 1000 + 5000000;
    state_machine_poll(&machine);
    check(machine.state == STATE_BALANCING && !hardware->pump_active &&
          machine.target_level == 750 && machine.target_valid && machine.session_id == session &&
          !machine.level_validated, "after 5 s pumps stop and the same game returns to balancing");
    state_machine_poll(&machine);
    check(machine.state == STATE_BALANCING && starts_with(hardware->first,"Target:") &&
          starts_with(hardware->second,"Current:"), "balancing level display resumes after the penalty");
    /* The Agent can re-tune and fail again: feedback is shown again. */
    unsigned messages = hardware->message_writes;
    press_submit(&machine);
    check(machine.state == STATE_FAILURE_RECOVERY && hardware->message_writes > messages &&
          row_equals(hardware->second,"Failed. Draining"), "a second failure shows feedback again");
    /* And can pass after re-tuning. */
    hardware->now += 1;
    state_machine_poll(&machine);
    hardware->now += 5000000;
    state_machine_poll(&machine);
    hardware->water_raw = 2062;
    press_submit(&machine);
    check(machine.state == STATE_REWARD_SEQUENCE && machine.level_validated,
          "a correct submission after the penalty reaches the reward");
    outputs_off();

    /* Reset during the penalty wins and starts the normal reset drain. */
    boot(&machine);
    tap(&machine,750,1913);
    hardware = mock_hardware();
    check(state_machine_set_tolerance(&machine,0) == APP_OK,"penalty reset tolerance");
    press_submit(&machine);
    hardware->submit = false;
    state_machine_poll(&machine);
    check(hardware->drain_active,"penalty drain running before Reset");
    hardware->reset = true;
    state_machine_poll(&machine);
    check(machine.state == STATE_RESETTING && !machine.target_valid &&
          row_equals(hardware->first,"Resetting..."), "Reset during the penalty cancels it");
    hardware->reset = false;
    outputs_off();

    /* Empty tank: nothing to drain; return to balancing at once. */
    boot(&machine);
    tap(&machine,750,24);
    hardware = mock_hardware();
    check(state_machine_set_tolerance(&machine,0) == APP_OK,"penalty empty tolerance");
    press_submit(&machine);
    hardware->submit = false;
    unsigned moves = hardware->movement_calls;
    hardware->now = 5;
    state_machine_poll(&machine);
    check(machine.state == STATE_BALANCING && !hardware->pump_active &&
          hardware->movement_calls == moves, "an empty tank is never drained and play resumes at once");
    outputs_off();

    /* Sensor reaches empty part-way: the drain stops before the time limit.
     * Dry-sensor noise a few units above 0 still counts as empty. */
    boot(&machine);
    tap(&machine,750,1913);
    hardware = mock_hardware();
    check(state_machine_set_tolerance(&machine,0) == APP_OK,"penalty early-empty tolerance");
    press_submit(&machine);
    hardware->submit = false;
    hardware->now = 10;
    state_machine_poll(&machine);
    check(machine.state == STATE_FAILURE_RECOVERY && hardware->drain_active,"drain starts while water remains");
    hardware->now = 10 + 1000000;
    hardware->water_raw = 60;                /* level 8: dry sensor noise */
    state_machine_poll(&machine);
    check(machine.state == STATE_BALANCING && !hardware->pump_active,
          "drain stops when the sensor reads empty, before 5 s");
    outputs_off();

    /* Sensor failure during the penalty latches FAULT with pumps off. */
    boot(&machine);
    tap(&machine,750,1913);
    hardware = mock_hardware();
    check(state_machine_set_tolerance(&machine,0) == APP_OK,"penalty sensor tolerance");
    press_submit(&machine);
    hardware->submit = false;
    hardware->water_raw = 4096;
    state_machine_poll(&machine);
    check(machine.state == STATE_FAULT && !hardware->pump_active &&
          row_equals(hardware->first,"Sensor error"), "sensor error during the penalty faults safely");
    outputs_off();

    /* A stale or wrong-session completion is ignored. */
    boot(&machine);
    tap(&machine,750,1913);
    hardware = mock_hardware();
    check(state_machine_set_tolerance(&machine,0) == APP_OK,"penalty stale tolerance");
    press_submit(&machine);
    AppEvent stale = {APP_EVENT_PENALTY_COMPLETE,0,NULL,machine.session_id + 1,false,false,false,0};
    state_machine_update(&machine,&stale);
    check(machine.state == STATE_FAILURE_RECOVERY,"wrong-session penalty completion is ignored");
    outputs_off();
}

/* Project 3: the camera reads the code automatically, so a failed read retries. */
static void test_read_retry(void) {
    StateMachine machine;
    boot(&machine);
    tap(&machine,500,1913);
    MockHardware *hardware = mock_hardware();
    check(state_machine_set_tolerance(&machine,0) == APP_OK,"retry test tolerance");
    press_submit(&machine);
    hardware->submit = false;
    check(machine.state == STATE_REWARD_SEQUENCE,"retry test reaches the reward");
    AppEvent failed = {APP_EVENT_READ_FAILED,0,NULL,machine.session_id,false,false,false,0};
    state_machine_update(&machine,&failed);
    hardware->now = 100;
    state_machine_poll(&machine);
    check(machine.state == STATE_READ_FAILED && row_equals(hardware->first,"Read failed") &&
          row_equals(hardware->second,"Retrying...") && !hardware->uv_on && !hardware->pump_active,
          "read failure shows Retrying... with outputs off");
    hardware->now = 100 + 499999;
    state_machine_poll(&machine);
    check(machine.state == STATE_READ_FAILED,"retry waits 0.5 s");
    hardware->now = 100 + 500000;
    state_machine_poll(&machine);
    check(machine.state == STATE_REWARD_SEQUENCE && machine.level_validated && !machine.reward_announced &&
          !machine.reward_wait_started && machine.transport.state == CAMERA_UNSYNCHRONIZED &&
          row_equals(hardware->first,"Level: 500") && row_equals(hardware->second,"Reading code..."),
          "after 0.5 s the read is retried with a fresh handshake");
    AppEvent wrong = {APP_EVENT_READ_RETRY,0,NULL,machine.session_id,false,false,false,0};
    state_machine_update(&machine,&failed);
    wrong.session_id = machine.session_id + 1;
    state_machine_update(&machine,&wrong);
    check(machine.state == STATE_READ_FAILED,"wrong-session retry is ignored");
    hardware->reset = true;
    state_machine_poll(&machine);
    check(machine.state == STATE_RESETTING,"Reset during read failure starts a new game");
    hardware->reset = false;
    outputs_off();
}

int main(void) {
    test_submit_window();
    test_lcd_reversal();
    test_submission_boundaries();
    test_production_reward();
    test_automatic_reward_timing();
    test_lcd_failure_priority();
    test_pump_limits_and_reset();
    test_manual_pump_safety();
    test_targets_and_knob();
    test_invalid_cards_and_initialization();
    test_failures();
    test_reset_and_sessions();
    test_lcd_feedback();
    test_ocr_display_policy();
    test_failure_penalty();
    test_read_retry();
    printf("Production coordinator: %u checks, %u failures.\n",checks,failures);
    return failures == 0 ? 0 : 1;
}
