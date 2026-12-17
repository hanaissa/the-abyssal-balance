#ifndef ABYSSAL_BUTTONS_H
#define ABYSSAL_BUTTONS_H

#include "AppTypes.h"

AppStatus buttons_init(void);

/* Raw (not debounced) level of both buttons; true = pressed.
 * Debouncing is done by the input task in AppRtos.c. */
AppStatus buttons_poll(ButtonEvents *events);

#endif
