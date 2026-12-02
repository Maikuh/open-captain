#include "hardware.h"

#include "hardware/adc.h"
#include "hardware/gpio.h"

#include <string.h>

enum { ADC_FIRST_PIN = 26, TRACK_MS = 240, TRACK_SAMPLE_MS = 7 };
typedef enum { TRACK, DOWN_EARLY, DOWN_LATE, UP_EARLY, UP_LATE, UNBIASED } ExpressionPhase;

typedef struct {
    McExpressionCalibration calibration;
    McExpressionFilter filter;
    McExpressionPresence presence;
    McExpressionProbe probe;
    uint32_t phase_at, last_sample;
    ExpressionPhase phase;
} ExpressionInput;

static const uint8_t expression_pins[MC_EXPRESSION_INPUTS] = {27, 28};
static ExpressionInput inputs[MC_EXPRESSION_INPUTS];

void mc_expression_inputs_init(void) {
    for (unsigned i = 0; i < MC_EXPRESSION_INPUTS; ++i) adc_gpio_init(expression_pins[i]);
}

uint16_t mc_board_expression_raw(unsigned input) {
    adc_select_input(expression_pins[input] - ADC_FIRST_PIN);
    (void)adc_read(); /* Discard the first conversion after switching the mux. */
    return adc_read();
}

void mc_expression_inputs_prepare(const McExpressionCalibration calibration[MC_EXPRESSION_INPUTS]) {
    memset(inputs, 0, sizeof(inputs));
    for (unsigned i = 0; i < MC_EXPRESSION_INPUTS; ++i) {
        inputs[i].calibration = calibration[i];
        gpio_disable_pulls(expression_pins[i]);
    }
}

static void track(McController *mc, unsigned index, uint32_t now, ExpressionInput *input) {
    if (now - input->last_sample < TRACK_SAMPLE_MS) return;
    input->last_sample = now;
    unsigned value;
    if (mc_expression_sample(&input->filter, input->calibration, mc_board_expression_raw(index), &value))
        mc_controller_expression(mc, index, value);
}

static void poll_input(McController *mc, unsigned index, uint32_t now) {
    /* A floating input may take tens of milliseconds to charge. Sample it twice under each pull. */
    static const uint8_t settle_ms[] = {
        [DOWN_EARLY] = 24, [DOWN_LATE] = 8, [UP_EARLY] = 24, [UP_LATE] = 8, [UNBIASED] = 8
    };
    ExpressionInput *input = &inputs[index];
    const unsigned pin = expression_pins[index];
    const uint32_t age = now - input->phase_at;
    if (input->phase == TRACK) {
        const ExpressionPhase other_phase = inputs[index ^ 1u].phase;
        const bool other_biased = other_phase != TRACK && other_phase != UNBIASED;
        if (other_biased || (input->presence.present && age < TRACK_MS)) {
            if (input->presence.present) track(mc, index, now, input);
            return;
        }
    }
    if (age < settle_ms[input->phase]) return;
    input->phase_at = now;
    switch (input->phase) {
        case TRACK:
            gpio_pull_down(pin);
            input->phase = DOWN_EARLY;
            break;
        case DOWN_EARLY:
            input->probe.down_early = mc_board_expression_raw(index);
            input->phase = DOWN_LATE;
            break;
        case DOWN_LATE:
            input->probe.down_late = mc_board_expression_raw(index);
            gpio_pull_up(pin);
            input->phase = UP_EARLY;
            break;
        case UP_EARLY:
            input->probe.up_early = mc_board_expression_raw(index);
            input->phase = UP_LATE;
            break;
        case UP_LATE: {
            const bool was_present = input->presence.present;
            input->probe.up_late = mc_board_expression_raw(index);
            gpio_disable_pulls(pin);
            if (!mc_expression_presence(&input->presence, input->probe) && was_present) {
                input->filter = (McExpressionFilter){0};
                mc_controller_expression_lost(mc, index);
            }
            input->phase = UNBIASED;
            break;
        }
        case UNBIASED:
            input->phase = TRACK;
            if (input->presence.present) track(mc, index, now, input);
            break;
    }
}

void mc_expression_inputs_poll(McController *mc, uint32_t now) {
    for (unsigned i = 0; i < MC_EXPRESSION_INPUTS; ++i) poll_input(mc, i, now);
}
