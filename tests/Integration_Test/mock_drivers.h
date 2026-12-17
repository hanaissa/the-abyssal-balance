#ifndef STAGE2_MOCK_DRIVERS_H
#define STAGE2_MOCK_DRIVERS_H
#include "AppTypes.h"
typedef struct {
    AppStatus pump_init_status, rfid_init_status, lcd_init_status, pump_apply_status;
    AppStatus card_status, target_status, lcd_write_status;
    uint16_t target, water_raw, pot_raw;
    bool submit, reset;
    bool reset_during_debounce;
    unsigned reset_gpio_reads;
    bool reset_during_water, reset_during_card, reset_during_target, reset_during_lcd;
    bool pump_active, uv_on;
    bool fill_active, drain_active;
    PumpCommand applied;
    bool submit_during_water, submit_during_lcd;
    bool reset_during_delay, submit_during_delay;
    unsigned sleeps, active_sleeps, active_water_reads, active_lcd_writes;
    char trace[4096];
    unsigned trace_count;
    unsigned pump_inits, stops, movement_calls, uv_on_calls;
    unsigned card_polls, target_reads, level_writes, message_writes, lcd_inits;
    unsigned adc_input, water_reads, pot_reads, unpowered_water_reads;
    bool water_powered;
    unsigned stops_at_last_display;
    uint16_t displayed_target, displayed_current;
    char first[17], second[17];
    bool usb_connected, camera_held, camera_saw_uv, send_saw_uv;
    bool reset_during_capture, reset_during_send;
    AppStatus camera_status;
    unsigned camera_inits, captures, releases, sent_bytes;
    uint32_t now, write_advance;
    char usb_output[128];
    unsigned webcam_requests;
    bool usb_write_failed;
    char usb_input[1024];
    unsigned usb_position, usb_size;
} MockHardware;
void mock_hardware_reset(void);
MockHardware *mock_hardware(void);
#endif
