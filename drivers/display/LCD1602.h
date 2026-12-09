
#ifndef ABYSSAL_LCD1602_H
#define ABYSSAL_LCD1602_H

#include <stdint.h>
#include "AppTypes.h"

AppStatus lcd1602_init(void);
/* Camera already initialized I2C1; preserve ordinary standalone LCD ownership. */
AppStatus lcd1602_init_shared_bus(void);
AppStatus lcd1602_show_levels(uint16_t target, uint16_t current);
/* Reuses show_levels formatting, with safety servicing between bus writes.
 * False cancels at the next complete LCD byte (APP_CANCELLED). The service must
 * not call LCD functions. Hardware failure takes priority (APP_ERROR),
 * disables further writes until explicit initialization, and retains the
 * existing bus timeout. */
AppStatus lcd1602_show_levels_serviced(uint16_t target, uint16_t current,
    bool (*service)(void *context), void *context);
AppStatus lcd1602_show_text(const char *text);
/* Write both rows, padding/truncating each to 16 characters. */
AppStatus lcd1602_show_lines(const char *first, const char *second);

#endif
