#ifndef ABYSSAL_APP_RTOS_H
#define ABYSSAL_APP_RTOS_H
#include "AppTypes.h"

/* Task table (Tutorial 7). Priorities follow Rate Monotonic: the shorter the
 * period, the higher the priority. Stacks are in words (4 bytes each).
 *
 * Task        Prio Period / wait               Stack  Why
 * input        6   5 ms vTaskDelayUntil        256    Buttons + debounce; Reset must stop the pump fast.
 * actuator     5   xPumpQueue, 20 ms timeout   256    Applies pump commands; every 20 ms stops the pump if
 *                                                       the tank is full/empty, data is stale or Reset is held.
 * supervisor   4   xWakeQueue, 20 ms timeout   1024   Runs the state machine: RFID library, printf, OCR text.
 * usb          3   20 ms vTaskDelayUntil       384    Moves laptop bytes into xUsbRxQueue.
 * sensor       2   250 ms vTaskDelayUntil      384    Water (9-sample filter) + knob, 9-sample array on stack.
 * display      1   xDisplayQueue (blocks)      512    LCD over I2C; slowest, nothing waits for it.
 *
 * 256 words is configMINIMAL_STACK_SIZE. The bigger stacks hold local
 * buffers and printf. configCHECK_FOR_STACK_OVERFLOW = 2 stops the pump and
 * halts if any stack is too small. */

#define RTOS_PRIO_INPUT       6
#define RTOS_PRIO_ACTUATOR    5
#define RTOS_PRIO_SUPERVISOR  4
#define RTOS_PRIO_USB         3
#define RTOS_PRIO_SENSOR      2
#define RTOS_PRIO_DISPLAY     1

#define RTOS_STACK_INPUT       256u
#define RTOS_STACK_ACTUATOR    256u
#define RTOS_STACK_SENSOR      384u
#define RTOS_STACK_SUPERVISOR 1024u
#define RTOS_STACK_USB         384u
#define RTOS_STACK_DISPLAY     512u

#define RTOS_INPUT_PERIOD_MS        5u
#define RTOS_DEBOUNCE_SAMPLES       4u
#define RTOS_SUPERVISOR_PERIOD_MS  20u
#define RTOS_ACTUATOR_WATCHDOG_MS  20u
#define RTOS_USB_PERIOD_MS         20u
#define RTOS_SENSOR_STALE_US  1000000u

#define RTOS_FAIL_LCD   0x1u
#define RTOS_FAIL_PUMP  0x2u
#define RTOS_FAIL_BUTTON 0x4u

typedef struct {
    uint32_t seq;
    uint32_t taken_at_us;
    AppStatus water_status;
    uint16_t level;
    AppStatus raw_status;
    uint16_t raw;
    AppStatus knob_status;
    PumpCommand knob;
} SensorSnapshot;

void app_rtos_create_objects(void);
void app_rtos_start(void *state_machine);

void app_rtos_buttons_raw(ButtonEvents *buttons);
void app_rtos_buttons_take_presses(ButtonEvents *buttons);
AppStatus app_rtos_sensor_latest(SensorSnapshot *snapshot);
AppStatus app_rtos_pump_request(PumpCommand command);
AppStatus app_rtos_display_lines(const char *first, const char *second);
AppStatus app_rtos_display_levels(uint16_t target, uint16_t current);
int app_rtos_usb_read_byte(void);
void app_rtos_usb_lock(void);
void app_rtos_usb_unlock(void);
uint32_t app_rtos_take_failures(void);
#endif
