#ifndef CAPTAIN_EXPRESSION_H
#define CAPTAIN_EXPRESSION_H

#include <stdbool.h>
#include <stdint.h>

#define MC_EXPRESSION_INPUTS 2u
#define MC_EXPRESSION_ADC_MAX 4095u

/* Both endpoints zero selects the uncalibrated input range. */
typedef struct { uint16_t heel, toe; } McExpressionCalibration;
typedef struct {
    unsigned filtered_times_eight;
    uint16_t position;
    bool initialized, moved;
} McExpressionFilter;
typedef struct { uint8_t driven_samples; bool present; } McExpressionPresence;

bool mc_expression_calibrated(McExpressionCalibration calibration);
/* An open analog input follows the weak pulls. Require two driven readings to reconnect. */
bool mc_expression_presence(McExpressionPresence *state, uint16_t pulled_down, uint16_t pulled_up);
unsigned mc_expression_value(McExpressionCalibration calibration, uint16_t raw);
/* Report a normalized 0–127 value after the input has moved. */
bool mc_expression_sample(McExpressionFilter *filter, McExpressionCalibration calibration,
                          uint16_t raw, unsigned *value);

#endif
