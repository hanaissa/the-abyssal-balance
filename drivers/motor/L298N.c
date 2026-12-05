#include "L298N.h"
#include "AppConfig.h"

#ifdef PICO_ON_DEVICE
#include "pico/stdlib.h"
#include "hardware/pwm.h"

/* PWM frequency at the default 125 MHz RP2040 clock:
 * 125,000,000 / (12.5 * (999 + 1)) = 10,000 Hz (10 kHz). */
#define PWM_STEPS 1000u
#define PWM_TOP (PWM_STEPS - 1u)
#define PWM_CLKDIV 12.5f
#define MAX_SPEED_PERCENT 100u

/* Short electrical gap (T4 p29) before turning on the other pump. */
#define SWITCH_DELAY_MS 1u

/* Hardware wiring summary:
 * - GP8 (ENA) controls the fill pump speed; GP9 (ENB) controls the drain pump.
 * - IN1/IN3 are wired HIGH and IN2/IN4 are wired LOW (fixed directions).
 * - Pumps use an external 12 V supply on the L298N, never the Pico 3V3 pin. */

static bool is_initialized = false;
static uint pwm_slice = 0u;
static PumpDirection current_direction = PUMP_STOP;

static void turn_pin_off(uint pin) {
    gpio_init(pin);
    gpio_put(pin, 0);
    gpio_set_dir(pin, GPIO_OUT);
}

static void stop_both_pumps(void) {
    pwm_set_gpio_level(PIN_PUMP_FILL_ENABLE, 0u);
    pwm_set_gpio_level(PIN_PUMP_DRAIN_ENABLE, 0u);
    turn_pin_off(PIN_PUMP_FILL_ENABLE);
    turn_pin_off(PIN_PUMP_DRAIN_ENABLE);
    pwm_set_enabled(pwm_slice, false);
    current_direction = PUMP_STOP;
}

static uint16_t speed_to_pwm_level(uint8_t speed_percent) {
    return (uint16_t)(((uint32_t)speed_percent * PWM_STEPS) / MAX_SPEED_PERCENT);
}

AppStatus l298n_init(void) {
    if (is_initialized) {
        stop_both_pumps();
        return APP_OK;
    }

    const uint fill_slice = pwm_gpio_to_slice_num(PIN_PUMP_FILL_ENABLE);
    const uint drain_slice = pwm_gpio_to_slice_num(PIN_PUMP_DRAIN_ENABLE);
    /* Even GPIOs use PWM channel A and odd GPIOs use channel B. */
    const bool same_channel =
        (PIN_PUMP_FILL_ENABLE % 2u) == (PIN_PUMP_DRAIN_ENABLE % 2u);

    if (PIN_PUMP_FILL_ENABLE == PIN_PUMP_DRAIN_ENABLE ||
        fill_slice != drain_slice ||
        same_channel) {
        is_initialized = false;
        current_direction = PUMP_STOP;
        return APP_ERROR;
    }

    /* Keep both enable pins LOW before configuring PWM. */
    turn_pin_off(PIN_PUMP_FILL_ENABLE);
    turn_pin_off(PIN_PUMP_DRAIN_ENABLE);

    pwm_set_enabled(fill_slice, false);
    pwm_set_wrap(fill_slice, PWM_TOP);
    pwm_set_clkdiv(fill_slice, PWM_CLKDIV);
    pwm_set_gpio_level(PIN_PUMP_FILL_ENABLE, 0u);
    pwm_set_gpio_level(PIN_PUMP_DRAIN_ENABLE, 0u);

    pwm_slice = fill_slice;
    current_direction = PUMP_STOP;
    is_initialized = true;
    return APP_OK;
}

AppStatus l298n_apply(PumpDirection direction, uint8_t speed_percent) {
    if (!is_initialized) {
        return APP_NOT_READY;
    }

    switch (direction) {
        case PUMP_STOP:
            stop_both_pumps();
            return APP_OK;

        case PUMP_FILL:
        case PUMP_DRAIN:
            if (speed_percent > MAX_SPEED_PERCENT) {
                stop_both_pumps();
                return APP_ERROR;
            }
            if (speed_percent == 0u) {
                stop_both_pumps();
                return APP_OK;
            }
            break;

        default:
            stop_both_pumps();
            return APP_ERROR;
    }

    uint16_t level = speed_to_pwm_level(speed_percent);
    uint active_pin;
    if (direction == PUMP_FILL) {
        active_pin = PIN_PUMP_FILL_ENABLE;
    } else {
        active_pin = PIN_PUMP_DRAIN_ENABLE;
    }

    /* Same pump already running: update its speed without stopping. */
    if (current_direction == direction) {
        pwm_set_gpio_level(active_pin, level);
        return APP_OK;
    }

    /* Stop both pumps first so fill and drain can never run at the same time. */
    stop_both_pumps();
    sleep_ms(SWITCH_DELAY_MS);

    if (direction == PUMP_FILL) {
        pwm_set_gpio_level(PIN_PUMP_FILL_ENABLE, level);
        pwm_set_gpio_level(PIN_PUMP_DRAIN_ENABLE, 0u);
    } else {
        pwm_set_gpio_level(PIN_PUMP_FILL_ENABLE, 0u);
        pwm_set_gpio_level(PIN_PUMP_DRAIN_ENABLE, level);
    }

    pwm_set_enabled(pwm_slice, true);
    /* Connect only the chosen pump pin to PWM; the other pin stays forced LOW. */
    gpio_set_function(active_pin, GPIO_FUNC_PWM);
    current_direction = direction;
    return APP_OK;
}

void l298n_emergency_stop(void) {
    if (!is_initialized) {
        return;
    }
    stop_both_pumps();
}
#else
AppStatus l298n_init(void) {
    return APP_NOT_READY;
}

AppStatus l298n_apply(PumpDirection direction, uint8_t speed_percent) {
    (void)direction;
    (void)speed_percent;
    return APP_NOT_READY;
}

void l298n_emergency_stop(void) {}
#endif
