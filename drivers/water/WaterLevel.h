#ifndef ABYSSAL_WATER_LEVEL_H
#define ABYSSAL_WATER_LEVEL_H
#include "AppTypes.h"

/* Calibration marks, in order: dry (0), tip just wet (500),
 * sensor 50% wet (750), fully wet (1000). */
#define WATER_LEVEL_CALIBRATION_POINTS 4

/* Initialize GP28/ADC2 (and the sensor power GPIO when
 * WATER_SENSOR_SWITCHED_POWER is 1) and load WATER_CALIBRATION_RAW. */
AppStatus water_level_init(void);
/* Raw ADC value for each mark. Values must be <= 4095 and strictly rising.
 * Invalid input disables calibration. RAM only; init restores the table. */
AppStatus water_level_set_calibration(const uint16_t raw[WATER_LEVEL_CALIBRATION_POINTS]);
void water_level_clear_calibration(void);
bool water_level_is_calibrated(void);
/* Straight-line conversion between the marks; clamps to 0..1000.
 * No ADC access. APP_ERROR for NULL output or raw > 4095;
 * APP_NOT_READY without calibration. Clears output on failure. */
AppStatus water_level_from_raw(uint16_t raw, uint16_t *level);
/* Average of 8 filtered readings (about 2 s) at one fixed depth, for
 * calibration. Does not apply calibration. */
AppStatus water_level_capture_calibration_point(uint16_t *raw);
/* Filtered, calibrated level 0..1000. One reading powers the sensor, waits
 * WATER_SENSOR_SETTLE_MS, takes 9 samples, powers it off and averages the
 * middle 5. Within WATER_SENSOR_READ_INTERVAL_MS of the previous reading the
 * previous raw value is reused. APP_NOT_READY without calibration; the raw
 * value stays available so applications can diagnose/calibrate. */
AppStatus water_level_read(uint16_t *level);
/* Same reading; service() runs during the settle wait (and once for a reused
 * reading). If it returns false the sensor is powered off and the read
 * cancels with APP_NOT_READY, clearing the output and last-raw validity. */
AppStatus water_level_read_serviced(uint16_t *level,
    bool (*service)(void *context), void *context);
/* One unfiltered ADC sample (0..4095), for wiring diagnostics. */
AppStatus water_level_read_raw(uint16_t *raw);
/* Filtered raw value behind the last successful reading.
 * APP_NOT_READY after init or a sampling failure; clears output on failure. */
AppStatus water_level_get_last_raw(uint16_t *raw);
#ifdef ABYSSAL_WATER_USB_TRACE
/* First ADC conversion of the batch behind the last filtered reading. */
AppStatus water_level_get_last_first_sample(uint16_t *raw);
#endif
bool water_level_within_tolerance(uint16_t level, uint16_t target, uint16_t tolerance);
#endif
