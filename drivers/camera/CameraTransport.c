#include "CameraTransport.h"
#include <stddef.h>
#include <stdio.h>
#ifdef PICO_ON_DEVICE
#include "pico/stdlib.h"
#include "pico/stdio_usb.h"
#endif

#include "../../camera_preview/response.h"

static bool id_matches(const char *stored, const uint8_t *id) {
    for (unsigned i = 0; i < REQUEST_ID_SIZE; ++i) {
        if ((uint8_t)stored[i] != id[i]) { return false; }
    }
    return true;
}
static bool valid_id(const uint8_t *id) {
    for (unsigned i = 0; i < REQUEST_ID_SIZE; ++i) {
        if (!((id[i] >= '0' && id[i] <= '9') || (id[i] >= 'A' && id[i] <= 'F'))) { return false; }
    }
    return true;
}
static bool command_is(const uint8_t *line, const char *prefix, unsigned length) {
    for (unsigned i = 0; i < length; ++i) {
        if (line[i] != (uint8_t)prefix[i]) { return false; }
    }
    return true;
}
void camera_transport_cancel(CameraTransport *transport) {
    for (unsigned i = 0; i < 17; ++i) {
        if (transport->sync_id[0] != 0) { transport->retired_sync[i] = transport->sync_id[i]; }
        if (transport->request_id[0] != 0) { transport->retired_request[i] = transport->request_id[i]; }
    }
    for (unsigned i = 0; i < 17; ++i) {
        transport->sync_id[i] = 0;
        transport->request_id[i] = 0;
    }
    transport->frame_crc = 0;
    transport->since = 0;
    transport->state = CAMERA_UNSYNCHRONIZED;
}
void camera_transport_init(CameraTransport *transport) {
    for (unsigned i = 0; i < 17; ++i) {
        transport->sync_id[i] = transport->request_id[i] = 0;
        transport->retired_sync[i] = transport->retired_request[i] = 0;
    }
    camera_transport_cancel(transport);
}
AppStatus camera_transport_command(CameraTransport *transport, const uint8_t *line,
    unsigned size, uint32_t now, bool authorized) {
    if (transport == NULL || line == NULL) { return APP_ERROR; }
    /* A callback may request cancellation, but must never acknowledge from
     * inside a sender. The caller releases the frame before processing SYNC. */
    if (transport->state == CAMERA_SENDING) { return APP_NOT_READY; }
    if (size == 22 && command_is(line,"SYNC1 ",6) && valid_id(line+6)) {
        if (id_matches(transport->retired_sync,line+6) ||
            id_matches(transport->sync_id,line+6)) { return APP_ERROR; }
        camera_transport_cancel(transport);
        for (unsigned i = 0; i < 16; ++i) { transport->sync_id[i] = (char)line[6+i]; }
        transport->since = now;
        transport->state = CAMERA_SYNCED;
        if (printf("\nSYNC_ACK1 %s\n",transport->sync_id) < 0) {
            camera_transport_cancel(transport); return APP_ERROR;
        }
        return APP_OK;
    }
    if (size == 38 && command_is(line,"ARM1 ",5) && line[21] == ' ' &&
        valid_id(line+5) && valid_id(line+22) && transport->state == CAMERA_SYNCED &&
        id_matches(transport->sync_id,line+5) && !id_matches(transport->sync_id,line+22) &&
        !id_matches(transport->retired_request,line+22) && authorized) {
        for (unsigned i = 0; i < 16; ++i) { transport->request_id[i] = (char)line[22+i]; }
        transport->state = CAMERA_ARMED;
        transport->since = now;
        if (printf("READY1 %s %s\n",transport->sync_id,transport->request_id) < 0) {
            camera_transport_cancel(transport); return APP_ERROR;
        }
        return APP_OK;
    }
    if (size == 18 && command_is(line,"C ",2) && valid_id(line+2) &&
        transport->state == CAMERA_ARMED && id_matches(transport->request_id,line+2) && authorized) {
        transport->state = CAMERA_SENDING;
        transport->since = now;
        return APP_OK;
    }
    return APP_ERROR;
}
void camera_transport_await_reply(CameraTransport *transport, uint32_t crc, uint32_t now) {
    if (transport->state == CAMERA_SENDING) {
        transport->frame_crc = crc;
        transport->since = now;
        transport->state = CAMERA_AWAITING_OCR;
    }
}
const char *camera_transport_reply(CameraTransport *transport, const uint8_t *line,
    unsigned size, char text[33]) {
    text[0] = 0;
    if (transport->state != CAMERA_AWAITING_OCR) { return "Unexpected reply"; }
    /* NOT IN CURRICULUM: Stage 4A approved shared existing OCR1/CRC validation. */
    const char *error = decode_response(line,size,(const uint8_t *)transport->request_id,
        transport->frame_crc,text);
    if (error == NULL) { camera_transport_cancel(transport); }
    return error;
}
AppStatus camera_transport_request_webcam(CameraTransport *transport, uint32_t now) {
    if (transport == NULL || transport->state != CAMERA_SENDING) { return APP_NOT_READY; }
#ifdef PICO_ON_DEVICE
    char message[32];
    int length = snprintf(message, sizeof message, "WEBCAM1 %s\n", transport->request_id);
    if (!stdio_usb_connected() || length <= 0 || length >= (int)sizeof message ||
        stdio_put_string(message, length, false, false) < 0) { return APP_ERROR; }
    camera_transport_await_reply(transport, 0, now);
    return APP_OK;
#else
    (void)now;
    return APP_UNSUPPORTED;
#endif
}
bool camera_transport_timed_out(CameraTransport *transport, uint32_t now, uint32_t budget) {
    if (transport->state != CAMERA_UNSYNCHRONIZED && (uint32_t)(now-transport->since) >= budget) {
        camera_transport_cancel(transport);
        return true;
    }
    return false;
}
