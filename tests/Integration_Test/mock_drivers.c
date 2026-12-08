#include <stddef.h>
#include "mock_drivers.h"
#include "AppConfig.h"
#include "RC522.h"
#include "LCD1602.h"
#include "Pump.h"
#include "Camera.h"
#include "hardware/adc.h"
#include "hardware/gpio.h"

static MockHardware hardware;

static void record(char operation) {
    if (hardware.trace_count + 1 < sizeof hardware.trace) {
        hardware.trace[hardware.trace_count++] = operation;
        hardware.trace[hardware.trace_count] = '\0';
    }
}

void mock_hardware_reset(void) {
    MockHardware empty = {0};
    hardware = empty;
    hardware.card_status = APP_NOT_READY;
    hardware.water_raw = 1850;
    hardware.pot_raw = 2048;
}

MockHardware *mock_hardware(void) { return &hardware; }

void adc_init(void) {}
void adc_gpio_init(unsigned pin) { (void)pin; }
void adc_select_input(unsigned input) { hardware.adc_input = input; }
uint16_t adc_read(void) {
    if (hardware.adc_input == 1) {
        record('W');
        ++hardware.water_reads;
        if (hardware.pump_active) { ++hardware.active_water_reads; }
        if (hardware.submit_during_water) { hardware.submit = true; }
        if (hardware.reset_during_water) { hardware.reset = true; }
        return hardware.water_raw;
    }
    record('P');
    ++hardware.pot_reads;
    return hardware.pot_raw;
}
void sleep_ms(uint32_t ms) {
    (void)ms;
    record('D');
    ++hardware.sleeps;
    if (hardware.pump_active) { ++hardware.active_sleeps; }
    if (hardware.reset_during_delay) { hardware.reset = true; }
    if (hardware.submit_during_delay) { hardware.submit = true; }
}
void gpio_init(unsigned pin) { (void)pin; }
void gpio_set_dir(unsigned pin, bool out) { (void)pin; (void)out; }
void gpio_pull_up(unsigned pin) { (void)pin; }
bool gpio_get(unsigned pin) {
    if (pin == PIN_SUBMIT_BUTTON) { return !hardware.submit; }
    if (pin == PIN_RESET_BUTTON) {
        ++hardware.reset_gpio_reads;
        if (hardware.reset_during_debounce &&
            (hardware.reset_gpio_reads == 2 || hardware.reset_gpio_reads == 3)) {
            return false;
        }
        return !hardware.reset;
    }
    return true;
}
void gpio_put(unsigned pin, bool value) {
    if (pin == PIN_UV_LED) {
        hardware.uv_on = value;
        if (value) { ++hardware.uv_on_calls; }
    }
}

AppStatus pump_init(void) { ++hardware.pump_inits; hardware.pump_active = false; return hardware.pump_init_status; }
void pump_stop(void) {
    record('S'); ++hardware.stops;
    hardware.pump_active = hardware.fill_active = hardware.drain_active = false;
}
AppStatus pump_apply(PumpCommand command) {
    record('A'); ++hardware.movement_calls;
    hardware.applied = command;
    hardware.fill_active = command.direction == PUMP_FILL && command.speed_percent != 0;
    hardware.drain_active = command.direction == PUMP_DRAIN && command.speed_percent != 0;
    hardware.pump_active = hardware.fill_active || hardware.drain_active;
    return hardware.pump_apply_status;
}
AppStatus pump_start_fill(uint8_t speed) { (void)speed; ++hardware.movement_calls; return APP_ERROR; }
AppStatus pump_start_drain(uint8_t speed) { (void)speed; ++hardware.movement_calls; return APP_ERROR; }

AppStatus rc522_init(void) { return hardware.rfid_init_status; }
AppStatus rc522_poll(RfidUid *uid) {
    ++hardware.card_polls;
    if (uid == NULL) { return APP_ERROR; }
    uid->length = 0;
    if (hardware.reset_during_card) { hardware.reset = true; }
    AppStatus status = hardware.card_status;
    if (status == APP_OK) {
        uid->length = 4;
        for (unsigned i = 0; i < 4; ++i) { uid->uid[i] = (uint16_t)(i + 1); }
        hardware.card_status = APP_NOT_READY;
    }
    return status;
}
AppStatus rc522_read_target_level(const RfidUid *uid, uint16_t *target) {
    ++hardware.target_reads;
    if (uid == NULL || uid->length != 4 || target == NULL) { return APP_ERROR; }
    if (hardware.reset_during_target) { hardware.reset = true; }
    *target = 0;
    if (hardware.target_status == APP_OK) { *target = hardware.target; }
    return hardware.target_status;
}

static void copy_row(char row[17], const char *text) {
    unsigned i = 0;
    while (i < 16 && text[i] != '\0') { row[i] = text[i]; ++i; }
    while (i < 16) { row[i] = ' '; ++i; }
    row[16] = '\0';
}

AppStatus lcd1602_init(void) { record('L'); ++hardware.lcd_inits; return hardware.lcd_init_status; }
AppStatus lcd1602_init_shared_bus(void) { return lcd1602_init(); }
AppStatus lcd1602_show_lines(const char *first, const char *second) {
    record('L');
    ++hardware.message_writes;
    hardware.stops_at_last_display = hardware.stops;
    if (first == NULL || second == NULL) { return APP_ERROR; }
    copy_row(hardware.first, first);
    copy_row(hardware.second, second);
    if (hardware.reset_during_lcd) { hardware.reset = true; }
    return hardware.lcd_write_status;
}
AppStatus lcd1602_show_levels(uint16_t target, uint16_t current) {
    record('L');
    if (hardware.pump_active) { ++hardware.active_lcd_writes; }
    ++hardware.level_writes;
    hardware.stops_at_last_display = hardware.stops;
    hardware.displayed_target = target;
    hardware.displayed_current = current;
    /* A real level refresh replaces both visible rows, including messages. */
    copy_row(hardware.first, "Target: ");
    copy_row(hardware.second, "Current: ");
    if (hardware.reset_during_lcd) { hardware.reset = true; }
    return hardware.lcd_write_status;
}
AppStatus lcd1602_show_text(const char *text) { return lcd1602_show_lines(text, ""); }

AppStatus lcd1602_show_levels_serviced(uint16_t target, uint16_t current,
    bool (*service)(void *context), void *context) {
    if (service != NULL && !service(context)) { return APP_CANCELLED; }
    record('B');
    AppStatus status = lcd1602_show_levels(target, current);
    if (hardware.submit_during_lcd) { hardware.submit = true; }
    bool cancelled = service != NULL && !service(context);
    record('E');
    if (status != APP_OK) { return status; }
    if (cancelled) { return APP_CANCELLED; }
    return status;
}

static uint8_t camera_pixels[CAMERA_FRAME_BYTES];
void stdio_init_all(void) {}
uint32_t time_us_32(void) { return hardware.now; }
bool stdio_usb_connected(void) { return hardware.usb_connected; }
int getchar_timeout_us(unsigned timeout) {
    (void)timeout;
    if (hardware.usb_position >= hardware.usb_size) { return -1; }
    return (uint8_t)hardware.usb_input[hardware.usb_position++];
}
int stdio_put_string(const char *data,int size,bool newline,bool translate) {
    (void)data; (void)newline; (void)translate;
    record('T');
    hardware.now += hardware.write_advance;
    hardware.sent_bytes += (unsigned)size;
    if (hardware.uv_on) { hardware.send_saw_uv = true; }
    if (hardware.reset_during_send) { hardware.reset = true; }
    return size;
}
AppStatus camera_init(void) { record('I'); ++hardware.camera_inits; return hardware.camera_status; }
AppStatus camera_capture(void) {
    record('C'); ++hardware.captures;
    hardware.camera_saw_uv = hardware.uv_on;
    if (hardware.reset_during_capture) { hardware.reset = true; }
    hardware.camera_held = hardware.camera_status == APP_OK;
    return hardware.camera_status;
}
AppStatus camera_get_frame(CameraFrame *frame) {
    if (!hardware.camera_held) { return APP_NOT_READY; }
    frame->data = camera_pixels; frame->length = sizeof camera_pixels;
    frame->width = CAMERA_FRAME_WIDTH; frame->height = CAMERA_FRAME_HEIGHT;
    return APP_OK;
}
void camera_release_frame(void) { record('R'); ++hardware.releases; hardware.camera_held = false; }
