#include "L298N.h"
#include "AppConfig.h"

#ifdef PICO_ON_DEVICE
#include "hardware/gpio.h"
#include "hardware/pwm.h"

#define L298N_PWM_TOP           999u
#define L298N_PWM_CLKDIV        12.5f
#define L298N_MAX_SPEED_PERCENT 100u

static bool g_ready = false;

static void l298n_force_all_off(void) {
    pwm_set_gpio_level(PIN_PUMP_FILL_ENABLE, 0u);
    pwm_set_gpio_level(PIN_PUMP_DRAIN_ENABLE, 0u);
}

AppStatus l298n_init(void) {
    const uint fill_slice = pwm_gpio_to_slice_num(PIN_PUMP_FILL_ENABLE);
    const uint drain_slice = pwm_gpio_to_slice_num(PIN_PUMP_DRAIN_ENABLE);

    gpio_set_function(PIN_PUMP_FILL_ENABLE, GPIO_FUNC_PWM);
    gpio_set_function(PIN_PUMP_DRAIN_ENABLE, GPIO_FUNC_PWM);

    pwm_set_wrap(fill_slice, L298N_PWM_TOP);
    pwm_set_clkdiv(fill_slice, L298N_PWM_CLKDIV);
    pwm_set_wrap(drain_slice, L298N_PWM_TOP);      /* GP8 and GP9 share slice 4: */
    pwm_set_clkdiv(drain_slice, L298N_PWM_CLKDIV); /* harmless repeat */

    l298n_force_all_off();                         /* 0 % duty before enabling */
    pwm_set_enabled(fill_slice, true);
    pwm_set_enabled(drain_slice, true);

    g_ready = true;
    return APP_OK;
}

AppStatus l298n_apply(PumpDirection direction, uint8_t speed_percent) {
    if (!g_ready) {
        return APP_NOT_READY;
    }
    if (direction != PUMP_STOP && direction != PUMP_FILL && direction != PUMP_DRAIN) {
        l298n_force_all_off();
        return APP_ERROR;
    }
    if (speed_percent > L298N_MAX_SPEED_PERCENT) {
        l298n_force_all_off();
        return APP_ERROR;
    }

    uint16_t level = (uint16_t)(((uint32_t)speed_percent * (L298N_PWM_TOP + 1u)) /
                                L298N_MAX_SPEED_PERCENT);
    if (direction == PUMP_STOP) { level = 0u; }

    /* Never run both pumps: the one not selected always gets 0 % duty. */
    pwm_set_gpio_level(PIN_PUMP_FILL_ENABLE, direction == PUMP_FILL ? level : 0u);
    pwm_set_gpio_level(PIN_PUMP_DRAIN_ENABLE, direction == PUMP_DRAIN ? level : 0u);
    return APP_OK;
}

void l298n_emergency_stop(void) {
    if (!g_ready) {
        return;
    }
    l298n_force_all_off();
}
#else
AppStatus l298n_init(void) {
    return APP_UNSUPPORTED;
}

AppStatus l298n_apply(PumpDirection direction, uint8_t speed_percent) {
    (void)direction;
    (void)speed_percent;
    return APP_UNSUPPORTED;
}

void l298n_emergency_stop(void) {}
#endif
