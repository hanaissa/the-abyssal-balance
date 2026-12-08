#include "CameraTransport.h"
#include <stddef.h>
#include <stdio.h>
#if !defined(ABYSSAL_USE_PICO_SDK) || ABYSSAL_USE_PICO_SDK
#include "pico/stdlib.h"
/* NOT IN CURRICULUM: Stage 4A approved existing USB stdio connection dependency. */
#include "pico/stdio_usb.h"
/* NOT IN CURRICULUM: Stage 4A approved reuse of existing image_crc32/static inline implementation. */
#include "../../camera_preview/crc32.h"

static AppStatus transport_ready(bool (*service)(void *context), void *context) {
    if (service != NULL && !service(context)) { return APP_CANCELLED; }
    /* NOT IN CURRICULUM: Stage 4A approved existing stdio_usb_connected. */
    return stdio_usb_connected() ? APP_OK : APP_NOT_READY;
}

AppStatus camera_transport_send_frame(const CameraFrame *frame, uint32_t *frame_crc,
    bool (*service)(void *context), void *context) {
    if (frame_crc == NULL) { return APP_ERROR; }
    *frame_crc = 0;
    if (frame == NULL || frame->data == NULL || frame->width != CAMERA_FRAME_WIDTH ||
        frame->height != CAMERA_FRAME_HEIGHT || frame->length != CAMERA_FRAME_BYTES) {
        return APP_ERROR;
    }
    AppStatus status = transport_ready(service, context);
    if (status != APP_OK) { return status; }
    /* NOT IN CURRICULUM: Stage 4A approved existing image_crc32 for frame/reply integrity. */
    uint32_t crc = image_crc32(frame->data, frame->length);
    status = transport_ready(service, context);
    if (status != APP_OK) { return status; }
    if (printf("ABYSSAL_RGB565 1 %u %u %lu %08lX\n", (unsigned)frame->width, (unsigned)frame->height,
        (unsigned long)frame->length, (unsigned long)crc) < 0) { return APP_ERROR; }
    for (size_t offset = 0; offset < frame->length; offset += 256) {
        status = transport_ready(service, context);
        if (status != APP_OK) { return status; }
        size_t count = frame->length - offset;
        if (count > 256) { count = 256; }
        /* NOT IN CURRICULUM: Stage 4A approved existing stdio_put_string raw binary writes.
         * Its return value does not confirm delivery; never retry an apparent short write. */
        (void)stdio_put_string((const char *)frame->data + offset, (int)count, false, false);
    }
    status = transport_ready(service, context);
    if (status != APP_OK) { return status; }
    static const char trailer[] = "\nEND_RGB565\n";
    /* NOT IN CURRICULUM: Stage 4A approved existing stdio_put_string raw trailer write. */
    (void)stdio_put_string(trailer, sizeof trailer - 1, false, false);
    status = transport_ready(service, context);
    if (status == APP_OK) { *frame_crc = crc; }
    return status;
}

#else
AppStatus camera_transport_send_frame(const CameraFrame *frame, uint32_t *frame_crc,
    bool (*service)(void *context), void *context) {
    (void)frame; (void)service; (void)context;
    if (frame_crc != NULL) { *frame_crc = 0; }
    return APP_UNSUPPORTED;
}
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
bool camera_transport_timed_out(CameraTransport *transport, uint32_t now, uint32_t budget) {
    if (transport->state != CAMERA_UNSYNCHRONIZED && (uint32_t)(now-transport->since) >= budget) {
        camera_transport_cancel(transport);
        return true;
    }
    return false;
}
