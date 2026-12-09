#ifndef ABYSSAL_BUTTONS_H
#define ABYSSAL_BUTTONS_H

#include "../../include/AppTypes.h"

AppStatus buttons_init(void);

AppStatus buttons_poll(ButtonEvents *events);

/* Two matching samples 20 ms apart, reporting only new presses. Blocks for
 * 20 ms; call from one control loop. Raw buttons_poll remains unchanged.
 * Call buttons_init first. NULL -> APP_ERROR; host -> APP_UNSUPPORTED. */
AppStatus buttons_poll_debounced(ButtonEvents *events);

/* Same debounce and edge policy, servicing safety inputs during the wait.
 * service returns false to cancel (APP_NOT_READY); it must not call this
 * function recursively. The ordinary blocking interface remains available. */
AppStatus buttons_poll_debounced_serviced(ButtonEvents *events,
    bool (*service)(void *context), void *context);

#endif
