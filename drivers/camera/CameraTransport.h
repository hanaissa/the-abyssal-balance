#ifndef ABYSSAL_CAMERA_TRANSPORT_H
#define ABYSSAL_CAMERA_TRANSPORT_H
#include "AppTypes.h"

/* USB webcam request/reply handshake; capture and pixels stay on the laptop. */
typedef enum {
    CAMERA_UNSYNCHRONIZED, CAMERA_SYNCED, CAMERA_ARMED,
    CAMERA_SENDING, CAMERA_AWAITING_OCR
} CameraTransportState;
typedef struct {
    CameraTransportState state;
    char sync_id[17], request_id[17];
    char retired_sync[17], retired_request[17];
    uint32_t since, frame_crc;
} CameraTransport;
void camera_transport_init(CameraTransport *transport);
void camera_transport_cancel(CameraTransport *transport);
AppStatus camera_transport_command(CameraTransport *transport, const uint8_t *line,
    unsigned size, uint32_t now, bool authorized);
void camera_transport_await_reply(CameraTransport *transport, uint32_t crc, uint32_t now);
/* Production webcam request: no image crosses Pico USB. OCR1 retains its
 * request ID and packet CRC; frame_crc is zero because the laptop owns pixels. */
AppStatus camera_transport_request_webcam(CameraTransport *transport, uint32_t now);
const char *camera_transport_reply(CameraTransport *transport, const uint8_t *line,
    unsigned size, char text[33]);
bool camera_transport_timed_out(CameraTransport *transport, uint32_t now, uint32_t budget);
#endif
