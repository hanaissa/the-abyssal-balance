#ifndef ABYSSAL_PUMP_H
#define ABYSSAL_PUMP_H
#include "AppTypes.h"
AppStatus pump_init(void);
AppStatus pump_start_fill(uint8_t speed_percent);
AppStatus pump_start_drain(uint8_t speed_percent);
AppStatus pump_apply(PumpCommand command);

void pump_stop(void);
#endif
