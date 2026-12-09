#ifndef SAFETY_PWM_H
#define SAFETY_PWM_H
#include <stdbool.h>
#include <stdint.h>
#define PWM_CHAN_A 0u
#define PWM_CHAN_B 1u
typedef struct { uint16_t wrap; float divider; } pwm_config;
unsigned pwm_gpio_to_slice_num(unsigned pin);
unsigned pwm_gpio_to_channel(unsigned pin);
pwm_config pwm_get_default_config(void);
void pwm_config_set_wrap(pwm_config *cfg, uint16_t wrap);
void pwm_config_set_clkdiv(pwm_config *cfg, float divider);
void pwm_init(unsigned slice, const pwm_config *cfg, bool enabled);
void pwm_set_enabled(unsigned slice, bool enabled);
void pwm_set_both_levels(unsigned slice, uint16_t a, uint16_t b);
void pwm_set_counter(unsigned slice, uint16_t value);
#endif
