#ifndef SAFETY_STDLIB_H
#define SAFETY_STDLIB_H
#include <stdint.h>
#include "hardware/gpio.h"
void sleep_ms(uint32_t delay);
void sleep_us(uint64_t delay);
#endif
