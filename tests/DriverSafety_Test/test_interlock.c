#include <stdio.h>
#include "AppConfig.h"
#include "Pump.h"
#include "hardware/gpio.h"
#include "hardware/pwm.h"

static unsigned checks, failures, overrides[2], both_off, enables, deadtimes;
static uint16_t levels[2];
static bool enabled;
static void check(bool condition, const char *message) {
    ++checks;
    if (!condition) { ++failures; printf("FAIL: %s\n", message); }
}
static bool active(unsigned channel) {
    return enabled && overrides[channel] == GPIO_OVERRIDE_NORMAL && levels[channel] != 0;
}
static void interlock(void) {
    check(!(active(0) && active(1)), "actual backend never enables both pumps");
}
void gpio_set_outover(unsigned pin, unsigned value) {
    check(pin == PIN_PUMP_FILL_ENABLE || pin == PIN_PUMP_DRAIN_ENABLE, "enable pin unchanged");
    overrides[pin == PIN_PUMP_FILL_ENABLE ? 0 : 1] = value;
    if (overrides[0] == GPIO_OVERRIDE_LOW && overrides[1] == GPIO_OVERRIDE_LOW) { ++both_off; }
    interlock();
}
void gpio_set_function(unsigned pin, unsigned function) {
    check(function == GPIO_FUNC_PWM, "existing PWM mapping");
    overrides[pin == PIN_PUMP_FILL_ENABLE ? 0 : 1] = GPIO_OVERRIDE_NORMAL;
    interlock();
}
unsigned pwm_gpio_to_slice_num(unsigned pin) { return pin / 2 % 8; }
unsigned pwm_gpio_to_channel(unsigned pin) { return pin % 2; }
pwm_config pwm_get_default_config(void) { pwm_config cfg = {0, 0}; return cfg; }
void pwm_config_set_wrap(pwm_config *cfg, uint16_t wrap) { cfg->wrap = wrap; }
void pwm_config_set_clkdiv(pwm_config *cfg, float divider) { cfg->divider = divider; }
void pwm_init(unsigned slice, const pwm_config *cfg, bool on) {
    check(slice == 4 && cfg->wrap == 999 && !on, "existing PWM initialization remains disabled");
    enabled = on; interlock();
}
void pwm_set_enabled(unsigned slice, bool on) {
    check(slice == 4, "shared slice unchanged");
    enabled = on;
    if (on) { ++enables; }
    interlock();
}
void pwm_set_both_levels(unsigned slice, uint16_t a, uint16_t b) {
    check(slice == 4 && !(a && b), "only selected PWM compare can be nonzero");
    levels[0] = a; levels[1] = b; interlock();
}
void pwm_set_counter(unsigned slice, uint16_t value) {
    check(slice == 4 && value == 0, "stop clears counter"); interlock();
}
uint32_t clock_get_hz(unsigned clock) { (void)clock; return 125000000u; }
void busy_wait_us_32(uint32_t delay) {
    ++deadtimes;
    check(delay == 10 && !enabled && !active(0) && !active(1), "existing delay occurs with both outputs OFF");
}
int main(void) {
    pump_stop();
    check(pump_init() == APP_OK && !active(0) && !active(1), "safe initialization");
    PumpCommand command = {PUMP_FILL, 60};
    check(pump_apply(command) == APP_OK && active(0) && !active(1), "fill selection");
    unsigned stops = both_off, starts = enables, gaps = deadtimes;
    command.speed_percent = 80;
    check(pump_apply(command) == APP_OK && active(0) && both_off == stops &&
        enables == starts && deadtimes == gaps && levels[0] == 800, "same-direction update does not pulse OFF");
    command.direction = PUMP_DRAIN;
    check(pump_apply(command) == APP_OK && !active(0) && active(1) && both_off > stops &&
        deadtimes > gaps, "switch forces both OFF before drain");
    command.speed_percent = 101;
    check(pump_apply(command) == APP_ERROR && !active(0) && !active(1), "invalid duty shuts down");
    command.speed_percent = 100;
    check(pump_apply(command) == APP_OK && levels[1] == 1000, "full duty uses existing count mapping");
    pump_stop();
    check(!enabled && !active(0) && !active(1) && !levels[0] && !levels[1], "emergency stop clears all outputs");
    command.direction = (PumpDirection)99;
    check(pump_apply(command) == APP_ERROR && !active(0) && !active(1), "invalid direction stays OFF");
    printf("L298N interlock: %u checks, %u failures.\n", checks, failures);
    return failures ? 1 : 0;
}
