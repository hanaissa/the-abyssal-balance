#ifndef INTEGRATION_STDLIB_H
#define INTEGRATION_STDLIB_H
#include <stdint.h>
#include <stdbool.h>
void sleep_ms(uint32_t ms);
void stdio_init_all(void);
uint32_t time_us_32(void);
int getchar_timeout_us(unsigned timeout);
int stdio_put_string(const char *data, int size, bool newline, bool translate);
#endif
