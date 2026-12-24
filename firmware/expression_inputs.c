#include "hardware.h"

#include "hardware/adc.h"
#include "hardware/gpio.h"

#include <string.h>

enum {
    ADC_FIRST_PIN = 26, PRESENT_TRACK_MS = 600, MOVING_TRACK_MS = 1200, MOVING_MS = 150,
    TRACK_SAMPLE_MS = 7,
    RECOVERY_FIRST_MS = 8, RECOVERY_MAX_MS = 64, RECOVERY_TOLERANCE = 7
};
typedef enum { TRACK, DOWN_EARLY, DOWN_LATE, UP_EARLY, UP_LATE, UNBIASED } ExpressionPhase;

typedef struct {
    McExpressionCalibration calibration;
    McExpressionFilter filter;
    McExpressionPresence presence;
    McExpressionProbe probe;
    uint32_t phase_at, last_sample, last_change, recovery_at;
    uint16_t before_probe;
    ExpressionPhase phase;
    bool recheck, rerouted;
} ExpressionInput;

/* Jack boards route each input when its jack mode is applied. */
#if MC_BOARD_JACKS
static int8_t expression_pins[MC_EXPRESSION_INPUTS] = {-1, -1};
#else
static int8_t expression_pins[MC_EXPRESSION_INPUTS] = {27, 28};
#endif
static ExpressionInput inputs[MC_EXPRESSION_INPUTS];

void mc_expression_inputs_init(void) {
    for (unsigned i = 0; i < MC_EXPRESSION_INPUTS; ++i) {
        if (expression_pins[i] >= 0) adc_gpio_init((unsigned)expression_pins[i]);
    }
}

void mc_expression_inputs_route(unsigned input, int pin) {
    if (input >= MC_EXPRESSION_INPUTS || expression_pins[input] == pin) return;
    if (expression_pins[input] >= 0) gpio_disable_pulls((unsigned)expression_pins[input]);
    expression_pins[input] = (int8_t)pin;
    inputs[input] = (ExpressionInput){.calibration = inputs[input].calibration, .rerouted = true};
    if (pin >= 0) adc_gpio_init((unsigned)pin);
}

uint16_t mc_board_expression_raw(unsigned input) {
    if (expression_pins[input] < 0) return 0;
    adc_select_input((unsigned)expression_pins[input] - ADC_FIRST_PIN);
    (void)adc_read(); /* Discard the first conversion after switching the mux. */
    return adc_read();
}

void mc_expression_inputs_prepare(const McExpressionCalibration calibration[MC_EXPRESSION_INPUTS]) {
    memset(inputs, 0, sizeof(inputs));
    for (unsigned i = 0; i < MC_EXPRESSION_INPUTS; ++i) {
        inputs[i].calibration = calibration[i];
        if (expression_pins[i] >= 0) gpio_disable_pulls((unsigned)expression_pins[i]);
    }
}

void mc_expression_inputs_suspend(void) {
    for (unsigned i = 0; i < MC_EXPRESSION_INPUTS; ++i) {
        if (expression_pins[i] >= 0) gpio_disable_pulls((unsigned)expression_pins[i]);
        inputs[i].phase = TRACK;
        inputs[i].recheck = true;
    }
}

void mc_expression_inputs_resume(McController *mc,
                                 const McExpressionCalibration calibration[MC_EXPRESSION_INPUTS]) {
    for (unsigned i = 0; i < MC_EXPRESSION_INPUTS; ++i) {
        ExpressionInput *input = &inputs[i];
        if (input->calibration.heel == calibration[i].heel && input->calibration.toe == calibration[i].toe)
            continue;
        *input = (ExpressionInput){.calibration = calibration[i]};
        mc_controller_expression_lost(mc, i);
    }
}

static void track(McController *mc, unsigned index, uint32_t now, ExpressionInput *input) {
    if (now - input->last_sample < TRACK_SAMPLE_MS) return;
    input->last_sample = now;
    unsigned value;
    if (mc_expression_sample(&input->filter, input->calibration, mc_board_expression_raw(index), &value)) {
        input->last_change = now;
        mc_controller_expression(mc, index, value);
    }
}

/* Each probe pauses tracking, so a connected pedal is rechecked less often and not mid-sweep. */
static uint32_t probe_interval(const ExpressionInput *input, uint32_t now) {
    return now - input->last_change < MOVING_MS ? MOVING_TRACK_MS : PRESENT_TRACK_MS;
}

static bool recovered(unsigned index, const ExpressionInput *input, uint32_t age) {
    if (!input->presence.present || age >= RECOVERY_MAX_MS) return true;
    const int change = (int)mc_board_expression_raw(index) - input->before_probe;
    return change >= -RECOVERY_TOLERANCE && change <= RECOVERY_TOLERANCE;
}

static void poll_input(McController *mc, unsigned index, uint32_t now) {
    /* A floating input may take tens of milliseconds to charge. Sample it twice under each pull. */
    static const uint8_t settle_ms[] = {
        [DOWN_EARLY] = 24, [DOWN_LATE] = 8, [UP_EARLY] = 24, [UP_LATE] = 8,
        [UNBIASED] = RECOVERY_FIRST_MS
    };
    ExpressionInput *input = &inputs[index];
    if (input->rerouted) {
        input->rerouted = false;
        input->phase_at = now;
        mc_controller_expression_lost(mc, index);
    }
    if (expression_pins[index] < 0) return;
    const unsigned pin = (unsigned)expression_pins[index];
    const uint32_t age = now - input->phase_at;
    if (input->phase == TRACK) {
        const ExpressionPhase other_phase = inputs[index ^ 1u].phase;
        const bool other_biased = other_phase != TRACK && other_phase != UNBIASED;
        if (other_biased || (input->presence.present && !input->recheck && age < probe_interval(input, now))) {
            if (input->presence.present && !input->recheck) track(mc, index, now, input);
            return;
        }
    }
    if (age < settle_ms[input->phase]) return;
    if (input->phase == UNBIASED) {
        /* Keep the pull-induced tail out of the filter. Bound the wait if the pedal moved. */
        if (age < RECOVERY_MAX_MS && now - input->recovery_at < TRACK_SAMPLE_MS) return;
        input->recovery_at = now;
        if (!recovered(index, input, age)) return;
    }
    input->phase_at = now;
    switch (input->phase) {
        case TRACK:
            input->before_probe = mc_board_expression_raw(index);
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
            input->recheck = false;
            input->recovery_at = now;
            input->phase = UNBIASED;
            break;
        }
        case UNBIASED:
            input->phase = TRACK;
            break;
    }
}

bool mc_expression_inputs_routed(unsigned input) { return expression_pins[input] >= 0; }

void mc_expression_inputs_poll(McController *mc, uint32_t now) {
    for (unsigned i = 0; i < MC_EXPRESSION_INPUTS; ++i) poll_input(mc, i, now);
}
