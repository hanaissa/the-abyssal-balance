#ifndef ABYSSAL_WATER_LEVEL_H
#define ABYSSAL_WATER_LEVEL_H
#include "AppTypes.h"
/* Initialize GP28/ADC2 and apply defaults: dry=25..37, 50%=1856..1988,
 * 75%=2025..2112, full=2304..2340 ADC counts. Gaps interpolate. */
AppStatus water_level_init(void);
typedef struct {
    uint16_t minimum, center, maximum;
} WaterLevelCalibrationPoint;
/* Apply dry/50%/75%/full ranges in order. Each must be 0..4095 with its
 * center inside the range; neighboring ranges must not overlap or touch.
 * Invalid input disables calibration. No overlap rule or saved profile is
 * applied on invalid input. Custom calibration is RAM-only; init restores
 * the default anchors. */
AppStatus water_level_set_calibration(const WaterLevelCalibrationPoint points[4]);
void water_level_clear_calibration(void);
bool water_level_is_calibrated(void);
/* Convert a water-sensor raw ADC measurement with the active calibration.
 * RFID targets are already calibrated and must not pass through this function.
 * No ADC access, delay, filtering or change to last-raw diagnostics.
 * APP_ERROR for NULL output or raw > 4095; APP_NOT_READY without calibration.
 * Clears valid output on failure. Valid endpoint values clamp to 0..1000. */
AppStatus water_level_from_raw(uint16_t raw, uint16_t *level);
/* Capture 16 median-filtered measurements (~1.5 seconds) at one fixed depth.
 * Returns their observed range and median; does not apply calibration. */
AppStatus water_level_capture_calibration_point(WaterLevelCalibrationPoint *point);
/* Filtered, calibrated level: dry=0, half=500, 75%=750, full=1000.
 * APP_NOT_READY if calibration has been cleared/rejected. Takes five
 * ADC samples 10 ms apart. Clears output on failure. Raw sample remains
 * available after an uncalibrated read so applications can diagnose/calibrate. */
AppStatus water_level_read(uint16_t *level);
/* Same five-sample median and calibration. Service safety inputs between
 * conversions and during the existing sample spacing. False cancels with
 * APP_NOT_READY and clears the output/last-raw validity. */
AppStatus water_level_read_serviced(uint16_t *level,
    bool (*service)(void *context), void *context);
/* Unscaled, unfiltered ADC sample (0..4095), for wiring/calibration diagnostics. */
AppStatus water_level_read_raw(uint16_t *raw);
/* Median ADC sample used by the last successful water_level_read().
 * APP_NOT_READY after init or a sampling failure; clears output on failure. */
AppStatus water_level_get_last_raw(uint16_t *raw);
bool water_level_within_tolerance(uint16_t level, uint16_t target, uint16_t tolerance);
#endif
