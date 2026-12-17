#include "response.h"
#include "crc32.h"
#include <stdbool.h>

static bool matches(const uint8_t *field, const char *literal) {
    for (unsigned i = 0; literal[i] != 0; ++i) {
        if (field[i] != literal[i]) return false;
    }
    return true;
}

static bool hex_equals(const uint8_t *field, uint32_t value) {
    const char digits[] = "0123456789ABCDEF";
    for (unsigned i = 0; i < 8; ++i) {
        if (field[7-i] != digits[value & 15u]) return false;
        value >>= 4;
    }
    return true;
}

const char *decode_response(const uint8_t *line, unsigned size, const uint8_t *id,
                            uint32_t frame_crc, char text[33]) {
    text[0] = 0;
    if (size < 46 || size >= RESPONSE_CAPACITY) return "Invalid reply";
    if (!matches(line, "OCR1|") || line[21] != '|' || line[30] != '|') return "Invalid reply";
    for (unsigned i = 0; i < REQUEST_ID_SIZE; ++i) {
        if (line[5+i] != id[i]) return "Wrong frame";
    }
    if (!hex_equals(line + 22, frame_crc)) return "Wrong frame";
    unsigned checksum = size - 8;
    if (line[checksum-1] != '|' || !hex_equals(line + checksum, image_crc32(line, checksum)))
        return "Invalid reply";

    unsigned pos;
    const char *error = NULL;
    if (matches(line + 31, "OK|")) pos = 34;
    else if (matches(line + 31, "FAIL|")) { pos = 36; error = "Read failed"; }
    else if (matches(line + 31, "OVERFLOW|")) { pos = 40; error = "Text too long"; }
    else return "Invalid reply";
    if (pos + 3 >= checksum || line[pos+2] != '|') return "Invalid reply";
    if (line[pos] < '0' || line[pos] > '9' || line[pos+1] < '0' || line[pos+1] > '9')
        return "Invalid reply";
    unsigned length = (line[pos]-'0') * 10 + line[pos+1]-'0';
    pos += 3;
    if (length > 32 || pos + length != checksum-1) return "Invalid reply";
    if (error != NULL && length == 0) return error;
    if (error != NULL || length == 0) return "Invalid reply";
    for (unsigned i = 0; i < length; ++i) {
        uint8_t c = line[pos+i];
        if (!(c == ' ' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9'))) return "Invalid reply";
    }
    for (unsigned i = 0; i < length; ++i) text[i] = line[pos+i];
    text[length] = 0;
    return NULL;
}

void response_line_reset(ResponseLine *line) {
    line->size = 0;
    line->discard = false;
}
AppStatus response_line_feed(ResponseLine *line, int byte) {
    if (byte < 0) { return APP_NOT_READY; }
    if (byte == '\n') { return line->discard ? APP_ERROR : APP_OK; }
    if (byte == '\r') { return APP_NOT_READY; }   /* accept CRLF line endings */
    if (line->discard) { return APP_NOT_READY; }
    if (byte < 32 || byte > 126 || line->size >= sizeof line->data) {
        line->discard = true;
    } else {
        line->data[line->size++] = (uint8_t)byte;
    }
    return APP_NOT_READY;
}
