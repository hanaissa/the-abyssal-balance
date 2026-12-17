#include "AppRtos.h"
#include "AppConfig.h"
#include "StateMachine.h"
#include "Buttons.h"
#include "LCD1602.h"
#include "L298N.h"
#include "Potentiometer.h"
#include "Pump.h"
#include "UV_LED.h"
#include "WaterLevel.h"
#include "OsPort.h"

#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "queue.h"
#include "semphr.h"
#include "task.h"

#include "pico/stdlib.h"
#include "pico/stdio_usb.h"

#define DISPLAY_QUEUE_LENGTH  6u
#define USB_RX_QUEUE_LENGTH 256u
#define USB_RX_BURST         64u
#define DISPLAY_SEND_TIMEOUT_MS 500u

typedef struct {
    bool levels;
    uint16_t target, current;
    char first[17], second[17];
} DisplayRequest;

typedef struct {
    ButtonEvents raw;
    ButtonEvents presses;
    uint32_t failures;
} SharedFlags;

/* Names follow Tutorial 7: x...Mutex / x...Queue handles, pvParameters,
 * xLastWake. Every object is created before vTaskStartScheduler(). */
static SharedFlags shared;                 /* protected by xSharedMutex */
static SensorSnapshot latest_snapshot;     /* protected by xSharedMutex */
static bool snapshot_valid;                /* protected by xSharedMutex */
static SemaphoreHandle_t xSharedMutex;     /* buttons, failures, sensor snapshot */
static SemaphoreHandle_t xUsbMutex;        /* one task at a time on the USB console */
static QueueHandle_t xWakeQueue;           /* length 1: wakes the supervisor early */
static QueueHandle_t xPumpQueue;           /* length 1: latest pump command wins */
static QueueHandle_t xDisplayQueue;        /* LCD requests, in order */
static QueueHandle_t xUsbRxQueue;          /* bytes received from the laptop */

volatile bool os_scheduler_started = false;   /* see OsPort.h */


static void force_outputs_off(void) {
    l298n_emergency_stop();
    (void)uv_led_set(false);
}

static void halt_safe(void) {
    vTaskSuspendAll();          /* no other task runs from here on (Tutorial 7) */
    force_outputs_off();
    for (;;) { tight_loop_contents(); }
}

void vApplicationStackOverflowHook(TaskHandle_t task, char *name) {
    (void)task; (void)name;
    halt_safe();
}

static void wake_supervisor(void) {
    uint8_t wake = 1;
    (void)xQueueOverwrite(xWakeQueue, &wake);
}

static void report_failure(uint32_t failure) {
    xSemaphoreTake(xSharedMutex, portMAX_DELAY);
    shared.failures |= failure;
    xSemaphoreGive(xSharedMutex);
    wake_supervisor();
}

typedef struct {
    bool stable;
    unsigned changed_for;
} Debounce;

static bool debounce_update(Debounce *d, bool raw) {
    if (raw == d->stable) { d->changed_for = 0; return false; }
    if (++d->changed_for < RTOS_DEBOUNCE_SAMPLES) { return false; }
    d->stable = raw;
    d->changed_for = 0;
    return raw;
}

static void input_task(void *pvParameters) {
    (void)pvParameters;
    Debounce submit = {false, 0}, reset = {false, 0};
    bool reset_was_down = false;
    TickType_t xLastWake = xTaskGetTickCount();
    for (;;) {
        ButtonEvents raw = {false, false};
        if (buttons_poll(&raw) != APP_OK) {
            pump_stop();
            report_failure(RTOS_FAIL_BUTTON);
        } else {
            bool submit_press = debounce_update(&submit, raw.submit_pressed);
            bool reset_press = debounce_update(&reset, raw.reset_pressed);
            xSemaphoreTake(xSharedMutex, portMAX_DELAY);
            shared.raw = raw;
            if (submit_press) { shared.presses.submit_pressed = true; }
            if (reset_press) { shared.presses.reset_pressed = true; }
            xSemaphoreGive(xSharedMutex);
            bool reset_edge = raw.reset_pressed && !reset_was_down;
            if (reset_edge) { pump_stop(); }
            if (reset_edge || submit_press) { wake_supervisor(); }
            reset_was_down = raw.reset_pressed;
        }
        vTaskDelayUntil(&xLastWake, pdMS_TO_TICKS(RTOS_INPUT_PERIOD_MS));
    }
}

static void sensor_task(void *pvParameters) {
    (void)pvParameters;
    uint32_t seq = 0;
    TickType_t xLastWake = xTaskGetTickCount();
    for (;;) {
        SensorSnapshot snapshot;
        memset(&snapshot, 0, sizeof snapshot);
        snapshot.water_status = water_level_read_fresh(&snapshot.level);
        snapshot.raw_status = water_level_get_last_raw(&snapshot.raw);
        snapshot.knob_status = potentiometer_command(&snapshot.knob);
        snapshot.taken_at_us = time_us_32();
        snapshot.seq = ++seq;
        xSemaphoreTake(xSharedMutex, portMAX_DELAY);
        latest_snapshot = snapshot;
        snapshot_valid = true;
        xSemaphoreGive(xSharedMutex);
        vTaskDelayUntil(&xLastWake, pdMS_TO_TICKS(WATER_SENSOR_READ_INTERVAL_MS));
    }
}

AppStatus app_rtos_sensor_latest(SensorSnapshot *snapshot) {
    if (snapshot == NULL) { return APP_ERROR; }
    xSemaphoreTake(xSharedMutex, portMAX_DELAY);
    bool valid = snapshot_valid;
    *snapshot = latest_snapshot;
    xSemaphoreGive(xSharedMutex);
    if (!valid) { return APP_NOT_READY; }
    if ((uint32_t)(time_us_32() - snapshot->taken_at_us) > RTOS_SENSOR_STALE_US) { return APP_ERROR; }
    return APP_OK;
}

static bool pump_blocked(PumpCommand command) {
    if (command.direction == PUMP_STOP || command.speed_percent == 0u) { return false; }
    xSemaphoreTake(xSharedMutex, portMAX_DELAY);
    bool reset_held = shared.raw.reset_pressed;
    xSemaphoreGive(xSharedMutex);
    if (reset_held) { return true; }
    SensorSnapshot snapshot;
    if (app_rtos_sensor_latest(&snapshot) != APP_OK || snapshot.water_status != APP_OK) {
        return true;
    }
    if (command.direction == PUMP_FILL && snapshot.level >= PUMP_FULL_STOP_LEVEL) { return true; }
    if (command.direction == PUMP_DRAIN && snapshot.level <= PUMP_EMPTY_STOP_LEVEL) { return true; }
    return false;
}

static void actuator_task(void *pvParameters) {
    (void)pvParameters;
    PumpCommand active = {PUMP_STOP, 0};
    for (;;) {
        PumpCommand command;
        if (xQueueReceive(xPumpQueue, &command, pdMS_TO_TICKS(RTOS_ACTUATOR_WATCHDOG_MS)) == pdTRUE) {
            if (pump_blocked(command)) {
                pump_stop();
                active.direction = PUMP_STOP;
            } else if (pump_apply(command) != APP_OK) {
                pump_stop();
                active.direction = PUMP_STOP;
                report_failure(RTOS_FAIL_PUMP);
            } else {
                active = command;
            }
        } else if (active.direction != PUMP_STOP && pump_blocked(active)) {
            pump_stop();
            active.direction = PUMP_STOP;
        }
    }
}

AppStatus app_rtos_pump_request(PumpCommand command) {
    return xQueueOverwrite(xPumpQueue, &command) == pdTRUE ? APP_OK : APP_ERROR;
}

static void display_task(void *pvParameters) {
    (void)pvParameters;
    for (;;) {
        DisplayRequest request;
        if (xQueueReceive(xDisplayQueue, &request, portMAX_DELAY) != pdTRUE) { continue; }
        AppStatus status = request.levels
            ? lcd1602_show_levels(request.target, request.current)
            : lcd1602_show_lines(request.first, request.second);
        if (status == APP_ERROR) {
            report_failure(RTOS_FAIL_LCD);
        }
    }
}

static void copy_row(char out[17], const char *text) {
    unsigned i = 0;
    if (text != NULL) {
        for (; i < 16 && text[i] != '\0'; ++i) { out[i] = text[i]; }
    }
    out[i] = '\0';
}

AppStatus app_rtos_display_lines(const char *first, const char *second) {
    if (first == NULL || second == NULL) { return APP_ERROR; }
    DisplayRequest request;
    memset(&request, 0, sizeof request);
    copy_row(request.first, first);
    copy_row(request.second, second);
    TickType_t wait = os_scheduler_running() ? pdMS_TO_TICKS(DISPLAY_SEND_TIMEOUT_MS) : 0;
    return xQueueSend(xDisplayQueue, &request, wait) == pdTRUE ? APP_OK : APP_ERROR;
}

AppStatus app_rtos_display_levels(uint16_t target, uint16_t current) {
    DisplayRequest request;
    memset(&request, 0, sizeof request);
    request.levels = true;
    request.target = target;
    request.current = current;
    return xQueueSend(xDisplayQueue, &request, 0) == pdTRUE ? APP_OK : APP_NOT_READY;
}

static void usb_task(void *pvParameters) {
    (void)pvParameters;
    TickType_t xLastWake = xTaskGetTickCount();
    for (;;) {
        if (stdio_usb_connected()) {
            xSemaphoreTake(xUsbMutex, portMAX_DELAY);
            for (unsigned i = 0; i < USB_RX_BURST; ++i) {
                int byte = getchar_timeout_us(0);
                if (byte < 0) { break; }
                uint8_t value = (uint8_t)byte;
                (void)xQueueSend(xUsbRxQueue, &value, 0);
            }
            xSemaphoreGive(xUsbMutex);
        }
        vTaskDelayUntil(&xLastWake, pdMS_TO_TICKS(RTOS_USB_PERIOD_MS));
    }
}

int app_rtos_usb_read_byte(void) {
    uint8_t value;
    return xQueueReceive(xUsbRxQueue, &value, 0) == pdTRUE ? (int)value : -1;
}

void app_rtos_usb_lock(void) {
    if (os_scheduler_running()) { xSemaphoreTake(xUsbMutex, portMAX_DELAY); }
}

void app_rtos_usb_unlock(void) {
    if (os_scheduler_running()) { xSemaphoreGive(xUsbMutex); }
}

static void supervisor_task(void *pvParameters) {
    StateMachine *machine = pvParameters;
    for (;;) {
        uint8_t wake;   /* blocked until a button/failure wakes us, or 20 ms pass */
        (void)xQueueReceive(xWakeQueue, &wake, pdMS_TO_TICKS(RTOS_SUPERVISOR_PERIOD_MS));
        state_machine_poll(machine);
    }
}

void app_rtos_buttons_raw(ButtonEvents *buttons) {
    xSemaphoreTake(xSharedMutex, portMAX_DELAY);
    *buttons = shared.raw;
    xSemaphoreGive(xSharedMutex);
}

void app_rtos_buttons_take_presses(ButtonEvents *buttons) {
    xSemaphoreTake(xSharedMutex, portMAX_DELAY);
    *buttons = shared.presses;
    shared.presses.submit_pressed = false;
    shared.presses.reset_pressed = false;
    xSemaphoreGive(xSharedMutex);
}

uint32_t app_rtos_take_failures(void) {
    xSemaphoreTake(xSharedMutex, portMAX_DELAY);
    uint32_t failures = shared.failures;
    shared.failures = 0;
    xSemaphoreGive(xSharedMutex);
    return failures;
}

void app_rtos_create_objects(void) {
    xSharedMutex = xSemaphoreCreateMutex();
    xWakeQueue = xQueueCreate(1, sizeof(uint8_t));
    xPumpQueue = xQueueCreate(1, sizeof(PumpCommand));
    xDisplayQueue = xQueueCreate(DISPLAY_QUEUE_LENGTH, sizeof(DisplayRequest));
    xUsbRxQueue = xQueueCreate(USB_RX_QUEUE_LENGTH, sizeof(uint8_t));
    xUsbMutex = xSemaphoreCreateMutex();
    if (xSharedMutex == NULL || xWakeQueue == NULL || xPumpQueue == NULL ||
        xDisplayQueue == NULL || xUsbRxQueue == NULL || xUsbMutex == NULL) {
        halt_safe();
    }
}

void app_rtos_start(void *state_machine) {
    bool ok =
        xTaskCreate(input_task, "input", RTOS_STACK_INPUT, NULL,
                    RTOS_PRIO_INPUT, NULL) == pdPASS &&
        xTaskCreate(actuator_task, "actuator", RTOS_STACK_ACTUATOR, NULL,
                    RTOS_PRIO_ACTUATOR, NULL) == pdPASS &&
        xTaskCreate(sensor_task, "sensor", RTOS_STACK_SENSOR, NULL,
                    RTOS_PRIO_SENSOR, NULL) == pdPASS &&
        xTaskCreate(supervisor_task, "supervisor", RTOS_STACK_SUPERVISOR, state_machine,
                    RTOS_PRIO_SUPERVISOR, NULL) == pdPASS &&
        xTaskCreate(usb_task, "usb", RTOS_STACK_USB, NULL,
                    RTOS_PRIO_USB, NULL) == pdPASS &&
        xTaskCreate(display_task, "display", RTOS_STACK_DISPLAY, NULL,
                    RTOS_PRIO_DISPLAY, NULL) == pdPASS;
    if (!ok) { halt_safe(); }
    os_scheduler_started = true;
    vTaskStartScheduler();    /* no return */
    halt_safe();
}
