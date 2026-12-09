#ifndef SAFETY_GPIO_H
#define SAFETY_GPIO_H
#include <stdbool.h>
#define GPIO_OVERRIDE_NORMAL 0u
#define GPIO_OVERRIDE_LOW 2u
#define GPIO_FUNC_PWM 4u
#define GPIO_FUNC_I2C 3u
void gpio_set_outover(unsigned pin, unsigned value);
void gpio_set_function(unsigned pin, unsigned function);
void gpio_pull_up(unsigned pin);
#endif
