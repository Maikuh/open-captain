#include "hardware.h"
#include "hardware/adc.h"
#include "hardware/gpio.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>

typedef enum { UNBIASED, PULL_DOWN, PULL_UP } Pull;
typedef struct {
    double voltage, pedal, open_time_constant, recovery_time_constant;
    Pull pull;
    bool connected;
} Jack;

static Jack jacks[] = {{.voltage = 900, .open_time_constant = 80, .recovery_time_constant = 2},
                      {.voltage = 3000, .open_time_constant = 18, .recovery_time_constant = 2}};
static unsigned selected, now, midi_count[2], last_value[2], switch_count, disturbed_until;
static uint16_t held_keys;
static uint16_t previous_conversion;
static bool settle_mux;
static McController controller;

void adc_gpio_init(unsigned pin) { assert(pin == 27 || pin == 28); }
static void set_pull(unsigned pin, Pull pull) {
    const unsigned jack = pin - 27u;
    assert(jack < 2 && jacks[jack ^ 1u].pull == UNBIASED);
    jacks[jack].pull = pull;
}

void gpio_pull_down(unsigned pin) { set_pull(pin, PULL_DOWN); }
void gpio_pull_up(unsigned pin) { set_pull(pin, PULL_UP); }
void gpio_disable_pulls(unsigned pin) { jacks[pin - 27].pull = UNBIASED; }

void adc_select_input(unsigned channel) {
    assert(channel == 1 || channel == 2);
    if (selected != channel - 1u) settle_mux = true;
    selected = channel - 1u;
}

uint16_t adc_read(void) {
    if (settle_mux) {
        settle_mux = false;
        return previous_conversion;
    }
    int reading = (int)(jacks[selected].voltage + .5);
    if (now < disturbed_until) {
        /* Both channels see a short disturbance coincident with the switch action. */
        const unsigned remaining = disturbed_until - now;
        reading += remaining > 90 ? -(int)remaining : (int)(remaining / 2u);
    }
    if (reading < 0) reading = 0;
    if (reading > (int)MC_EXPRESSION_ADC_MAX) reading = MC_EXPRESSION_ADC_MAX;
    previous_conversion = (uint16_t)reading;
    return previous_conversion;
}

static void midi(void *context, McPort port, const uint8_t *bytes, unsigned length) {
    (void)context;
    if (port != MC_USB) return;
    assert(length == 3 && bytes[0] == 0xb0);
    if (bytes[1] == 74) {
        assert(bytes[2] == 127);
        ++switch_count;
        disturbed_until = now + 150u;
        return;
    }
    assert(bytes[1] == 1 || bytes[1] == 7);
    const unsigned jack = bytes[1] == 7;
    ++midi_count[jack];
    last_value[jack] = bytes[2];
}

static int read_byte(void *context) {
    const char **source = context;
    return **source ? (unsigned char)*(*source)++ : -1;
}

static bool load_page(void *context, unsigned page, McPage *target) {
    (void)context;
    if (page) return false;
    const char *source = "[keyA]\nshort_dw1=[1][CC][74][127]\n";
    McParseReport report;
    mc_page_defaults(target);
    return mc_page_parse(target, read_byte, &source, &report);
}

static void advance(unsigned ms) {
    for (unsigned t = 0; t < ms; ++t) {
        for (unsigned i = 0; i < 2; ++i) {
            Jack *jack = &jacks[i];
            const double rail = jack->pull == PULL_DOWN ? 0 : 4095;
            const double target = jack->connected ?
                (jack->pull == UNBIASED ? jack->pedal : .82 * jack->pedal + .18 * rail) : rail;
            const double time_constant = jack->connected ?
                (jack->pull == UNBIASED ? jack->recovery_time_constant : 2) :
                jack->pull == UNBIASED ? 1200 : jack->open_time_constant;
            jack->voltage += (target - jack->voltage) / time_constant;
        }
        mc_expression_inputs_poll(&controller, now);
        mc_controller_poll(&controller, held_keys, now++);
    }
}

static void expect_idle(unsigned jack, unsigned minimum, unsigned maximum) {
    advance(600);
    const unsigned value = last_value[jack];
    assert(value >= minimum && value <= maximum);
    const unsigned messages = midi_count[jack];
    advance(1800);
    assert(midi_count[jack] == messages);
    assert(controller.view.expression_input == jack + 1u);
    assert(controller.view.expression_value == (value * 100u + 63u) / 127u);
}

int main(void) {
    const McExpressionCalibration calibration[] = {{650, 3200}, {3000, 800}};
    mc_controller_init(&controller, (McPlatform){.midi = midi, .load_page = load_page}, 0, 0, 0);
    mc_expression_inputs_init();
    mc_expression_inputs_prepare(calibration);
    advance(260);
    for (unsigned press = 0; press < 4; ++press) {
        held_keys = MC_KEY_A;
        advance(80);
        held_keys = 0;
        advance(221);
    }
    advance(3000);
    assert(switch_count == 4);
    assert(!controller.view.expression_input && !midi_count[0] && !midi_count[1]);

    jacks[0].connected = true;
    jacks[0].pedal = 650;
    advance(380);
    assert(!controller.view.expression_input && !midi_count[0]);
    jacks[0].pedal = 3200;
    advance(500);
    assert(controller.view.expression_input == 1 && controller.view.expression_value == 100);
    assert(midi_count[0] && last_value[0] == 127 && !midi_count[1]);

    /* At a low-voltage heel, the last pull can push the reading into pedal travel. */
    jacks[0].recovery_time_constant = 12;
    jacks[0].pedal = 650;
    expect_idle(0, 0, 0);
    jacks[0].pedal = 3200;
    expect_idle(0, 127, 127);

    jacks[1].connected = true;
    jacks[1].pedal = 3000;
    advance(380);
    jacks[1].pedal = 800;
    advance(500);
    assert(controller.view.expression_input == 2 && controller.view.expression_value == 100);
    assert(midi_count[1] && last_value[1] == 127);

    /* Verify the opposite polarity and a stationary position within the sweep. */
    jacks[1].recovery_time_constant = 12;
    jacks[1].pedal = 3000;
    expect_idle(1, 0, 0);
    jacks[1].pedal = 1900;
    expect_idle(1, 63, 65);
    jacks[1].pedal = 800;
    expect_idle(1, 127, 127);

    /* Opening the wizard releases any active pull. An unplug during the wizard
       must be detected before performance sampling resumes. */
    mc_expression_inputs_suspend();
    assert(jacks[0].pull == UNBIASED && jacks[1].pull == UNBIASED);
    const unsigned before_resume = midi_count[1];
    jacks[1].voltage = 2000;
    jacks[1].connected = false;
    mc_expression_inputs_resume(&controller, calibration);
    advance(250);
    assert(midi_count[1] == before_resume);
    assert(controller.view.expression_input == 1 && controller.view.expression_value == 100);

    /* Changing one input's calibration keeps the other input's displayed position. */
    mc_expression_inputs_suspend();
    const McExpressionCalibration recalibrated[] = {{650, 3200}, {2900, 800}};
    mc_expression_inputs_resume(&controller, recalibrated);
    assert(controller.view.expression_input == 1 && controller.view.expression_value == 100);
    jacks[1].connected = true;
    jacks[1].pedal = 2900;
    advance(400);
    jacks[1].pedal = 3000;
    advance(400);
    assert(last_value[1] == 0 && controller.view.expression_input == 2);

    const unsigned before_unplug = midi_count[1];
    jacks[1].connected = false;
    advance(1400);
    assert(midi_count[1] == before_unplug);
    assert(controller.view.expression_input == 1 && controller.view.expression_value == 100);
    jacks[0].connected = false;
    advance(1400);
    assert(!controller.view.expression_input);
    const unsigned sent0 = midi_count[0], sent1 = midi_count[1];
    advance(3000);
    assert(midi_count[0] == sent0 && midi_count[1] == sent1 && !controller.view.expression_input);

    /* A jack switched away from expression stops sampling until it is routed back. */
    jacks[1].connected = true;
    jacks[1].pedal = 3000;
    advance(400);
    jacks[1].pedal = 800;
    advance(500);
    assert(controller.view.expression_input == 2);
    mc_expression_inputs_route(1, -1);
    mc_expression_inputs_route(1, -1);
    assert(jacks[1].pull == UNBIASED);
    const unsigned unrouted = midi_count[1];
    jacks[1].pedal = 3000;
    advance(1400);
    assert(midi_count[1] == unrouted && !controller.view.expression_input);
    mc_expression_inputs_route(1, 28);
    advance(400);
    jacks[1].pedal = 800;
    advance(500);
    assert(midi_count[1] > unrouted && controller.view.expression_input == 2);
    puts("Expression input checks passed");
    return 0;
}
