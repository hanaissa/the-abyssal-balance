#ifndef ABYSSAL_OS_PORT_H
#define ABYSSAL_OS_PORT_H
#include <stdbool.h>
#include <stdint.h>

#if defined(ABYSSAL_USE_FREERTOS) && ABYSSAL_USE_FREERTOS
#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"
#include "pico/stdlib.h"

typedef SemaphoreHandle_t OsMutex;

/* Set by app_rtos_start() just before vTaskStartScheduler() (Tutorial 7).
 * Before that, init code runs in main() and must use sleep_ms (Tutorial 4). */
extern volatile bool os_scheduler_started;

static inline bool os_scheduler_running(void) {
    return os_scheduler_started;
}
static inline void os_delay_ms(uint32_t ms) {
    if (os_scheduler_running()) {
        TickType_t ticks = pdMS_TO_TICKS(ms);
        vTaskDelay(ticks == 0 ? 1 : ticks);
    } else {
        sleep_ms(ms);
    }
}
static inline OsMutex os_mutex_create(void) { return xSemaphoreCreateMutex(); }
static inline void os_mutex_lock(OsMutex mutex) {
    if (mutex != NULL && os_scheduler_running()) { (void)xSemaphoreTake(mutex, portMAX_DELAY); }
}
static inline void os_mutex_unlock(OsMutex mutex) {
    if (mutex != NULL && os_scheduler_running()) { (void)xSemaphoreGive(mutex); }
}

#else

typedef void *OsMutex;
#ifdef PICO_ON_DEVICE
#include "pico/stdlib.h"
static inline void os_delay_ms(uint32_t ms) { sleep_ms(ms); }
#else
static inline void os_delay_ms(uint32_t ms) { (void)ms; }
#endif
static inline OsMutex os_mutex_create(void) { return (OsMutex)0; }
static inline void os_mutex_lock(OsMutex mutex) { (void)mutex; }
static inline void os_mutex_unlock(OsMutex mutex) { (void)mutex; }

#endif
#endif
