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
/* One bounded byte step. APP_NOT_READY=incomplete, APP_ERROR=discarded line.
 * Caller resets after consuming a completed line; overlong/binary lines are
 * discarded through LF, never interpreted as commands or image delimiters. */
AppStatus response_line_feed(ResponseLine *line, int byte);

/* NULL means success. Errors are short LCD messages. */
const char *read_line(uint8_t *line, unsigned capacity, unsigned *size, uint32_t budget);
const char *decode_response(const uint8_t *line, unsigned size, const uint8_t *id,
                            uint32_t frame_crc, char text[33]);
void split_rows(const char text[33], char first[17], char second[17]);
#endif
