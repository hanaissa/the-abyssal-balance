#include <stddef.h>
#include <stdio.h>
#include "LCD1602.h"
#include "hardware/gpio.h"
#include "hardware/i2c.h"

static unsigned checks, failures, writes, nibbles, cancel_at, calls, fail_at, bus_inits;
static uint8_t bytes[34], high_nibble;
static bool fail_write;
static void check(bool condition, const char *message) {
    ++checks;
    if (!condition) { ++failures; printf("FAIL: %s\n",message); }
}
void gpio_set_function(unsigned pin, unsigned function) { (void)pin; (void)function; }
void gpio_pull_up(unsigned pin) { (void)pin; }
void sleep_ms(uint32_t delay) { (void)delay; }
void sleep_us(uint64_t delay) { (void)delay; }
unsigned i2c_init(int port, unsigned baud) { (void)port; ++bus_inits; return baud; }
int i2c_write_timeout_us(int port, uint8_t address, const uint8_t *data,
    size_t length, bool nostop, unsigned timeout) {
    (void)port; (void)address; (void)nostop;
    check(length == 1 && timeout == 10000, "existing bounded bus operation");
    ++writes;
    if (fail_write || (fail_at != 0 && writes == fail_at)) { return -1; }
    if ((*data & 4u) != 0) {
        if (nibbles % 2 == 0) { high_nibble = *data & 0xf0u; }
        else if (nibbles / 2 < sizeof bytes) {
            bytes[nibbles / 2] = high_nibble | (*data >> 4);
        }
        ++nibbles;
    }
    return 1;
}
static bool service(void *context) {
    unsigned *count = context;
    ++*count;
    return writes < cancel_at;
}
static void reset_capture(void) { writes = nibbles = calls = 0; }
int main(void) {
    check(lcd1602_init() == APP_OK, "real LCD initialization");
    unsigned previous_inits = bus_inits;
    check(lcd1602_init_shared_bus() == APP_OK && bus_inits == previous_inits,
        "camera-owned bus initialization does not reconfigure I2C");
    check(lcd1602_init() == APP_OK && bus_inits == previous_inits+1,
        "standalone LCD initialization retains bus ownership");
    reset_capture();
    cancel_at = 1000;
    check(lcd1602_show_levels_serviced(750,500,service,&calls) == APP_OK &&
        writes == 204 && calls >= writes, "serviced refresh retains existing formatting and services every write");
    check(bytes[0] == 0x80 && bytes[1] == 'T' && bytes[17] == 0xc0 && bytes[18] == 'C',
        "target/current row formatting retained");
    for (unsigned interrupted_write = 1; interrupted_write < 204; ++interrupted_write) {
        reset_capture();
        cancel_at = interrupted_write;
        check(lcd1602_show_levels_serviced(750,500,service,&calls) == APP_CANCELLED && nibbles % 2 == 0,
            "cancellation after each bus write finishes the current LCD byte");
        reset_capture();
        check(lcd1602_show_lines("Resetting...", "") == APP_OK && nibbles == 68 &&
            bytes[0] == 0x80 && bytes[1] == 'R' && bytes[17] == 0xc0 && bytes[18] == ' ',
            "callback is detached before Reset display; byte alignment and blank row survive");
    }
    reset_capture();
    fail_write = true;
    cancel_at = 1000;
    check(lcd1602_show_levels_serviced(750,500,service,&calls) == APP_ERROR && writes == 1,
        "real I2C failure propagates without unbounded retry");
    fail_write = false;
    reset_capture();
    check(lcd1602_show_lines("Submitted","Correct!") == APP_NOT_READY && writes == 0 && calls == 0,
        "hardware failure disables subsequent writes and detaches callback");
    check(lcd1602_init() == APP_OK, "explicit initialization restores test display");
    reset_capture();
    cancel_at = 1; fail_at = 2;
    check(lcd1602_show_levels_serviced(750,500,service,&calls) == APP_ERROR && writes == 2,
        "cancellation followed by a same-byte hardware failure returns hardware error");
    unsigned failed_writes = writes;
    check(lcd1602_show_lines("Resetting...", "") == APP_NOT_READY && writes == failed_writes,
        "no bus writes after combined cancellation/hardware failure");
    printf("LCD safety service: %u checks, %u failures.\n", checks, failures);
    return failures ? 1 : 0;
}
