#ifndef ABYSSAL_CAMERA_TRANSPORT_H
#define ABYSSAL_CAMERA_TRANSPORT_H
#include "Camera.h"

/* Send one existing QVGA RGB565 frame, without capturing or taking ownership.
 * The caller must release the frame after return on every outcome. Single
 * writer only: service must not write USB, recurse or change/release the frame.
 * False service -> APP_CANCELLED; disconnect -> APP_NOT_READY; invalid frame
 * or output error -> APP_ERROR. No trailer is issued after detected interruption.
 * APP_OK means all writes were attempted, NOT verified USB delivery. Only the
 * receiver's length, CRC and trailer checks establish a complete valid image.
 * SDK writes and the existing CRC calculation block. Service runs before/after
 * CRC, around the header, between payload chunks and around the trailer.
 * No automatic retries, synchronization, deadlines or OCR handling here.
 * frame_crc is cleared on failure and set on APP_OK for OCR reply validation. */
AppStatus camera_transport_send_frame(const CameraFrame *frame, uint32_t *frame_crc,
    bool (*service)(void *context), void *context);

/* Handshake logic is called only when the previous sender is quiescent and
 * its frame released. The standalone caller supplies deadlines/authorization. */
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
const char *camera_transport_reply(CameraTransport *transport, const uint8_t *line,
    unsigned size, char text[33]);
bool camera_transport_timed_out(CameraTransport *transport, uint32_t now, uint32_t budget);
#endif
