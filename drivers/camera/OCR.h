#ifndef ABYSSAL_OCR_H
#define ABYSSAL_OCR_H
#include "AppTypes.h"
#include "Camera.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t x, y, width, height; /* Region after rotation; all zero = full frame. */
    uint8_t rotation;            /* Clockwise quarter turns, 0..3. */
    bool light_text;             /* false: dark ink; true: bright UV-revealed ink. */
    bool single_line;            /* Select the line with strongest glyph evidence. */
} OCRConfig;
typedef struct {
    uint16_t components, glyphs, lines, rejected;
    uint8_t minimum_confidence; /* Classifier probability percent; not a guarantee. */
} OCRDiagnostics;

/* Default Pico builds send frames to the laptop over USB. APP_NOT_READY with
 * ocr_is_busy()==true means pending: keep the frame and poll again. Cancel
 * before releasing a pending frame. There is a 120-second overall deadline.
 * With ABYSSAL_OCR_ON_LAPTOP=OFF, the legacy standalone recognizer recognizes
 * separated A-Z/0-9, spaces, line breaks and colons; output is uppercase.
 * The legacy recognizer does not support cursive or arbitrary punctuation.
 * Neither mode can compensate for unreadable optical focus.
 * The legacy mode has no PC dependency. Laptop mode requires tools/ocr/laptop.py.
 * One control loop; static scratch storage is reused each call. */
AppStatus ocr_init(void);
/* Initialize camera and capture separately; recognizes the current frame.
 * APP_NOT_READY before init, without a frame, for empty/ambiguous input.
 * APP_ERROR for bad arguments/frame/ROI or insufficient output capacity.
 * On failure a valid output buffer is cleared. Never returns canned text. */
AppStatus ocr_read_text(char *buffer, uint16_t capacity);
/* Same operation on a supplied frame. The legacy model runs in host tests;
 * the USB bridge returns APP_UNSUPPORTED in a non-Pico build. Laptop mode
 * recognizes one line and reports confidence as unknown (zero). */
AppStatus ocr_read_frame(const CameraFrame *frame, char *buffer, uint16_t capacity);
AppStatus ocr_configure(const OCRConfig *config);
AppStatus ocr_get_diagnostics(OCRDiagnostics *diagnostics);
bool ocr_is_busy(void);
void ocr_cancel(void);
#ifdef __cplusplus
}
#endif
#endif
