#ifndef ABYSSAL_APP_EVENTS_H
#define ABYSSAL_APP_EVENTS_H
#include "AppTypes.h"
typedef enum {
    APP_EVENT_NONE, APP_EVENT_RFID_AUTHORIZED, APP_EVENT_SUBMIT,
    APP_EVENT_RESET, APP_EVENT_OCR_READY, APP_EVENT_ERROR,
    APP_EVENT_CHECK_PASSED, APP_EVENT_CHECK_FAILED, APP_EVENT_RESET_COMPLETE, APP_EVENT_READ_FAILED,
    /* Project 3: failure penalty drain finished -> back to BALANCING. */
    APP_EVENT_PENALTY_COMPLETE,
    /* Project 3: retry the camera/OCR read after a READ_FAILED delay. */
    APP_EVENT_READ_RETRY,
    APP_EVENT_CHECK_UNSTABLE
} AppEventType;
typedef struct {
    AppEventType type;
    /* Calibrated 0..1000, copied directly from the RFID target record. */
    uint16_t target_level;
    const char *text;
    /* Internal gameplay token, distinct from the USB protocol request ID.
     * Required on delayed check results and OCR results. */
    uint32_t session_id;
    /* Set from the same input sample so fault > reset > normal event. */
    bool reset_requested;
    bool fault_requested;
    /* Calibrated sensor snapshot associated with a Submit press. */
    bool sensor_valid;
    uint16_t current_level;
} AppEvent;
#endif
