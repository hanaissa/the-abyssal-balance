#ifndef WATER_TEST_GPIO_H
#define WATER_TEST_GPIO_H
#include <stdbool.h>
#define GPIO_IN 0
#define GPIO_OUT 1
enum gpio_drive_strength { GPIO_DRIVE_STRENGTH_2MA, GPIO_DRIVE_STRENGTH_4MA,
    GPIO_DRIVE_STRENGTH_8MA, GPIO_DRIVE_STRENGTH_12MA };
void gpio_init(unsigned pin);
void gpio_set_dir(unsigned pin, bool out);
void gpio_put(unsigned pin, bool value);
void gpio_set_drive_strength(unsigned pin, enum gpio_drive_strength drive);
#endif
