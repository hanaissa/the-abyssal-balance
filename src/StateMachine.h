#ifndef ABYSSAL_STATE_MACHINE_H
#define ABYSSAL_STATE_MACHINE_H
#include "AppEvents.h"
#include "CameraTransport.h"
#include "../camera_preview/response.h"
typedef struct {
    SystemState state;
    uint16_t target_level; /* Calibrated 0..1000, never raw ADC counts. */
    bool target_valid;
    bool level_validated;
    uint32_t session_id;
    char recognized_text[33];
    uint16_t current_level;
    uint16_t lcd_level;
    bool lcd_level_valid;
    int lcd_direction, lcd_pending_direction;
    uint16_t lcd_pending_level;
    uint32_t lcd_pending_at;
    bool sensor_valid;
    uint16_t submission_tolerance;
    bool tolerance_configured;
    PumpCommand manual_command; /* Existing potentiometer mapping; manual BALANCING only. */
    bool started;
    bool lcd_ready;
    bool uv_ready;
    bool reset_held;
    bool reset_timer_started;
    uint32_t reset_started_at;
    bool submit_down; /* Raw Submit inhibits movement before debounce completes. */
    bool controls_interrupted; /* Service callback cancelled blocking work. */
    uint32_t check_started_at, check_last_sample_at;
    uint16_t check_levels[3]; /* last levels of the Submit check (CHECK_WINDOW) */
    unsigned check_samples;
    bool check_retry;
    bool message_valid; /* Prevent normal refreshes from replacing state feedback. */
    SystemState message_state;
    CameraTransport transport;
    ResponseLine reply_line;
    uint32_t handshake_budget, transfer_budget, ocr_budget;
    bool reward_configured;
    bool reward_wait_started;
    uint32_t reward_wait_since;
    bool reward_announced;
    bool reward_uv_on;
    uint32_t uv_on_since; /* Timestamp for approved nonblocking UV settling. */
    bool capture_ready;
    /* Project 3 failure penalty: timed drain in FAILURE_RECOVERY. */
    bool penalty_timer_started;
    uint32_t penalty_started_at;
    /* Project 3 reward retry: delay before READ_FAILED retries the read. */
    bool retry_timer_started;
    uint32_t read_failed_at;
} StateMachine;

/* Initialize once for this machine's lifetime. Restart gameplay with RESET,
 * not init(), so delayed events cannot reuse a previous session token. */
void state_machine_init(StateMachine *machine);
/* No default tolerance is selected. Invalid configuration leaves it unchanged.
 * Values are calibrated units, bounded by the complete 0..1000 level span.
 * APP_NOT_READY while checking or after validation protects the accepted policy. */
AppStatus state_machine_set_tolerance(StateMachine *machine, uint16_t tolerance);
/* Explicit production budgets in microseconds, no defaults. Configure outside
 * reward; zero and values above the unsigned elapsed half-range are rejected. */
AppStatus state_machine_set_reward_budgets(StateMachine *machine,
    uint32_t handshake, uint32_t transfer, uint32_t ocr);
/* Approved readiness, signalled after UV is ON for the matching session.
 * Coordinator polls its settling delay only when gameplay values are approved. */
AppStatus state_machine_reward_ready(StateMachine *machine, uint32_t session_id);
/* Implemented in main.c. BALANCING permits manual pump commands.
 * RESETTING permits bounded draining only. FAILURE_RECOVERY permits a timed
 * penalty drain only, then returns to BALANCING. READ_FAILED retries the
 * reward read after a short delay. Startup faults are latched.
 * A configured reward turns UV off after displaying the text or on Reset/fault.
 * Camera initializes shared I2C1 before LCD.
 * Safety inputs are serviced during debounce, sampling and level writes.
 * Individual SDK calls still block; no measured Reset latency is claimed. */
void state_machine_start(StateMachine *machine);
void state_machine_poll(StateMachine *machine);
/* Shared shutdown paths used by the transition rules and the game loop. */
AppStatus state_machine_stop_outputs(StateMachine *machine);
void state_machine_enter_fault(StateMachine *machine);
/* Guarded transition logic stops pumps on Submit, Reset, fault and state exit.
 * It never starts pumps, UV, capture or USB.
 * Submit requires a valid sensor snapshot and an explicitly configured
 * tolerance. Check events must agree with that stored comparison snapshot.
 * The game loop issues RESET_COMPLETE on a calibrated empty reading after Reset release,
 * PENALTY_COMPLETE when the failure penalty time ends and READ_RETRY after the
 * READ_FAILED delay. Both carry the current session_id.
 * Fault is latched: fault clearance/reinitialization is a later integration
 * step. Unlisted events are ignored. The caller initializes every event field. */
void state_machine_update(StateMachine *machine, const AppEvent *event);
SystemState state_machine_state(const StateMachine *machine);
#endif
