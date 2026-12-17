#ifndef ABYSSAL_CAMERA_TRANSPORT_H
#define ABYSSAL_CAMERA_TRANSPORT_H
#include "AppTypes.h"

typedef enum {
    CAMERA_UNSYNCHRONIZED, CAMERA_SYNCED, CAMERA_ARMED,
    CAMERA_SENDING,      /* capture allowed: Pico is about to send WEBCAM1 */
    CAMERA_AWAITING_OCR
} CameraTransportState;
typedef struct {
    CameraTransportState state;
    char sync_id[17], request_id[17];
    char retired_sync[17], retired_request[17];
    uint32_t since;
    uint32_t frame_crc;  /* always 0 since the laptop webcam takes the photo;
                            the laptop echoes 00000000 in its OCR1 reply */
} CameraTransport;
void camera_transport_init(CameraTransport *transport);
void camera_transport_cancel(CameraTransport *transport);
AppStatus camera_transport_command(CameraTransport *transport, const uint8_t *line,
    unsigned size, uint32_t now, bool authorized);
AppStatus camera_transport_request_webcam(CameraTransport *transport, uint32_t now);
const char *camera_transport_reply(CameraTransport *transport, const uint8_t *line,
    unsigned size, char text[33]);
bool camera_transport_timed_out(CameraTransport *transport, uint32_t now, uint32_t budget);
#endif
