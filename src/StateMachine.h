#ifndef ABYSSAL_STATE_MACHINE_H
#define ABYSSAL_STATE_MACHINE_H
#include "AppEvents.h"
#include "CameraTransport.h"
#include "response.h"
typedef struct {
    SystemState state;
    uint16_t target_level;
    bool target_valid;
    bool level_validated;
    uint32_t session_id;
    char recognized_text[33];
    uint16_t current_level;
    uint16_t lcd_level;
    bool lcd_level_valid;
    bool lcd_levels_shown;
    bool rfid_retry_shown;   /* "Scan card again" already on the LCD */
    uint16_t lcd_shown_target, lcd_shown_current;
    int lcd_direction, lcd_pending_direction;
    uint16_t lcd_pending_level;
    uint32_t lcd_pending_at;
    bool sensor_valid;
    uint16_t submission_tolerance;
    bool tolerance_configured;
    PumpCommand manual_command;
    bool started;
    bool lcd_ready;
    bool uv_ready;
    bool reset_held;
    bool reset_timer_started;
    uint32_t reset_started_at;
    bool submit_down;
    bool controls_interrupted;
    uint32_t check_started_at, check_last_sample_at;
    uint16_t check_levels[3];
    unsigned check_samples;
    bool check_retry;
    bool message_valid;
    SystemState message_state;
    CameraTransport transport;
    ResponseLine reply_line;
    uint32_t handshake_budget, transfer_budget, ocr_budget;
    bool reward_configured;
    bool reward_wait_started;
    uint32_t reward_wait_since;
    bool reward_announced;
    bool reward_uv_on;
    uint32_t uv_on_since;
    bool capture_ready;
    bool penalty_timer_started;
    uint32_t penalty_started_at;
    bool retry_timer_started;
    uint32_t read_failed_at;
} StateMachine;

void state_machine_init(StateMachine *machine);
AppStatus state_machine_set_tolerance(StateMachine *machine, uint16_t tolerance);
AppStatus state_machine_set_reward_budgets(StateMachine *machine,
    uint32_t handshake, uint32_t transfer, uint32_t ocr);
AppStatus state_machine_reward_ready(StateMachine *machine, uint32_t session_id);
void state_machine_start(StateMachine *machine);
void state_machine_poll(StateMachine *machine);
AppStatus state_machine_stop_outputs(StateMachine *machine);
void state_machine_enter_fault(StateMachine *machine);
void state_machine_update(StateMachine *machine, const AppEvent *event);
#endif
