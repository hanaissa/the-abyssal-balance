#ifndef REPLACEMENT_SENSOR_ESTIMATE_H
#define REPLACEMENT_SENSOR_ESTIMATE_H

/* Replacement-sensor dry, half, 75%, and full capture medians. */
static unsigned estimate_water_units(unsigned raw) {
    static const struct {
        unsigned raw, units;
    } points[] = {{34, 0}, {1665, 500}, {1836, 750}, {2058, 1000}};
    if (raw <= points[0].raw) { return 0; }
    for (unsigned i = 1; i < sizeof points / sizeof points[0]; ++i) {
        if (raw <= points[i].raw) {
            unsigned width = points[i].raw - points[i - 1].raw;
            unsigned offset = raw - points[i - 1].raw;
            unsigned rise = points[i].units - points[i - 1].units;
            return points[i - 1].units + (offset * rise + width / 2) / width;
        }
    }
    return 1000;
}

#endif
