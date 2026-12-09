#ifndef SAFETY_I2C_H
#define SAFETY_I2C_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#define i2c1 1
unsigned i2c_init(int port, unsigned baud);
int i2c_write_timeout_us(int port, uint8_t address, const uint8_t *data,
    size_t length, bool nostop, unsigned timeout);
#endif
