#ifndef ABYSSAL_WATER_LEVEL_H
#define ABYSSAL_WATER_LEVEL_H
#include "AppTypes.h"

#define WATER_LEVEL_CALIBRATION_POINTS 8

AppStatus water_level_init(void);
AppStatus water_level_set_calibration(const uint16_t raw[WATER_LEVEL_CALIBRATION_POINTS]);
void water_level_clear_calibration(void);
bool water_level_is_calibrated(void);
AppStatus water_level_from_raw(uint16_t raw, uint16_t *level);
AppStatus water_level_capture_calibration_point(uint16_t *raw);
/* Filtered reading (median of WATER_SENSOR_SAMPLES), 0..1000. Called by sensor_task. */
AppStatus water_level_read_fresh(uint16_t *level);
AppStatus water_level_read_raw(uint16_t *raw);
AppStatus water_level_get_last_raw(uint16_t *raw);
bool water_level_within_tolerance(uint16_t level, uint16_t target, uint16_t tolerance);
#endif
