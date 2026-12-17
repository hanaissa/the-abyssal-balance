#ifndef ABYSSAL_APP_EVENTS_H
#define ABYSSAL_APP_EVENTS_H
#include "AppTypes.h"
typedef enum {
    APP_EVENT_NONE, APP_EVENT_RFID_AUTHORIZED, APP_EVENT_SUBMIT,
    APP_EVENT_RESET, APP_EVENT_OCR_READY, APP_EVENT_ERROR,
    APP_EVENT_CHECK_PASSED, APP_EVENT_CHECK_FAILED, APP_EVENT_RESET_COMPLETE, APP_EVENT_READ_FAILED,
    APP_EVENT_PENALTY_COMPLETE,
    APP_EVENT_READ_RETRY,
    APP_EVENT_CHECK_UNSTABLE
} AppEventType;
typedef struct {
    AppEventType type;
    uint16_t target_level;
    const char *text;
    uint32_t session_id;
    bool reset_requested;
    bool fault_requested;
    bool sensor_valid;
    uint16_t current_level;
} AppEvent;
#endif
