#include "captain/expression.h"

enum { MIN_CALIBRATION_SPAN = 256, DEFAULT_HYSTERESIS = 28 };

static unsigned distance(uint16_t a, uint16_t b) {
    return a > b ? a - b : b - a;
}

bool mc_expression_calibrated(McExpressionCalibration calibration) {
    return calibration.heel <= MC_EXPRESSION_ADC_MAX && calibration.toe <= MC_EXPRESSION_ADC_MAX &&
           distance(calibration.heel, calibration.toe) >= MIN_CALIBRATION_SPAN;
}

bool mc_expression_presence(McExpressionPresence *state, McExpressionProbe probe) {
    enum { MAX_DRIVEN_SWING = 2050, MIN_OPEN_SWING = 2460, MIN_CHARGING_DELTA = 64 };
    const unsigned swing = distance(probe.down_late, probe.up_late);
    const bool charging = probe.down_early >= probe.down_late + MIN_CHARGING_DELTA &&
                          probe.up_late >= probe.up_early + MIN_CHARGING_DELTA;
    if (charging || swing >= MIN_OPEN_SWING || (!state->present && swing > MAX_DRIVEN_SWING)) {
        *state = (McExpressionPresence){0};
    } else if (!state->present && ++state->driven_samples == 2) {
        state->present = true;
    }
    return state->present;
}

unsigned mc_expression_value(McExpressionCalibration calibration, uint16_t raw) {
    if (!mc_expression_calibrated(calibration)) {
        if (raw <= 32) return 0;
        if (raw >= MC_EXPRESSION_ADC_MAX - 32u) return 127;
        return (raw * 127u + MC_EXPRESSION_ADC_MAX / 2u) / MC_EXPRESSION_ADC_MAX;
    }
    const unsigned span = distance(calibration.heel, calibration.toe);
    /* Leave a small margin for noise and mechanical drift at each endpoint. */
    const int margin = span / 128u < 8u ? 8 : (int)(span / 128u);
    const int travel = calibration.toe > calibration.heel ? (int)raw - calibration.heel
                                                        : (int)calibration.heel - raw;
    if (travel <= margin) return 0;
    if (travel >= (int)span - margin) return 127;
    const unsigned usable = span - 2u * (unsigned)margin;
    return ((unsigned)(travel - margin) * 127u + usable / 2u) / usable;
}

bool mc_expression_sample(McExpressionFilter *filter, McExpressionCalibration calibration,
                          uint16_t raw, unsigned *value) {
    if (!filter->initialized) {
        filter->initialized = true;
        filter->filtered_times_eight = raw * 8u;
        filter->position = raw;
        return false;
    }
    filter->filtered_times_eight = (filter->filtered_times_eight * 7u + raw * 8u) / 8u;
    const uint16_t filtered = (uint16_t)(filter->filtered_times_eight / 8u);
    const bool calibrated = mc_expression_calibrated(calibration);
    unsigned hysteresis = DEFAULT_HYSTERESIS;
    if (calibrated) {
        hysteresis = distance(calibration.heel, calibration.toe) / 146u;
        if (hysteresis < 8u) hysteresis = 8u;
    }
    if (distance(filtered, filter->position) >= hysteresis) {
        filter->position = filtered;
        filter->moved = true;
    }
    if (!filter->moved) return false;
    *value = mc_expression_value(calibration, filter->position);
    /* After motion, let the output settle all the way to either endpoint. */
    if (calibrated && *value != 0 && *value != 127) {
        const unsigned settled = mc_expression_value(calibration, filtered);
        if (settled == 0 || settled == 127) {
            filter->position = filtered;
            *value = settled;
        }
    }
    return true;
}
