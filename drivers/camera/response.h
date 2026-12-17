#ifndef ABYSSAL_RESPONSE_H
#define ABYSSAL_RESPONSE_H
#include <stdint.h>
#include "AppTypes.h"

#define REQUEST_ID_SIZE 16
#define RESPONSE_CAPACITY 88

typedef struct {
    uint8_t data[RESPONSE_CAPACITY];
    unsigned size;
    bool discard;
} ResponseLine;
void response_line_reset(ResponseLine *line);
AppStatus response_line_feed(ResponseLine *line, int byte);

const char *decode_response(const uint8_t *line, unsigned size, const uint8_t *id,
                            uint32_t frame_crc, char text[33]);
#endif
