#include "Pump.h"
#include "L298N.h"
#include "OsPort.h"

/* Pump.c only adds a lock: the input task (reset) and the actuator task
 * both drive the pumps. All range checks live in L298N.c. */
static OsMutex pump_lock;

AppStatus pump_init(void) {
    AppStatus status;

    if (pump_lock == 0) { pump_lock = os_mutex_create(); }
    l298n_emergency_stop();
    status = l298n_init();
    if (status != APP_OK) {
        l298n_emergency_stop();
    }
    return status;
}

AppStatus pump_apply(PumpCommand command) {
    os_mutex_lock(pump_lock);
    AppStatus status = l298n_apply(command.direction, command.speed_percent);
    if (status != APP_OK) { l298n_emergency_stop(); }
    os_mutex_unlock(pump_lock);
    return status;
}

void pump_stop(void) {
    os_mutex_lock(pump_lock);
    l298n_emergency_stop();
    os_mutex_unlock(pump_lock);
}
