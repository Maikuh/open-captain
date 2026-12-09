#include "hardware.h"

#include "hardware/gpio.h"

typedef struct { uint8_t tip, ring; } JackPins;

/* CH2 is wired in the opposite pin order to CH1. */
static const JackPins jack_pins[MC_JACKS] = {{26, 27}, {29, 28}};
static McJackMode applied[MC_JACKS];
static bool configured;

static void sense(unsigned pin) {
    gpio_init(pin);
    gpio_pull_up(pin);
}

/* A footswitch plug in an expression jack shorts the driven contact to the sleeve. */
static void drive(unsigned pin, bool level) {
    gpio_init(pin);
    gpio_disable_pulls(pin);
    gpio_set_drive_strength(pin, GPIO_DRIVE_STRENGTH_2MA);
    gpio_put(pin, level);
    gpio_set_dir(pin, GPIO_OUT);
}

static void apply_jack(unsigned jack, McJackMode mode) {
    const JackPins *pins = &jack_pins[jack];
    int expression_pin = -1;
    mc_expression_inputs_route(jack, -1);
    switch (mode) {
        case MC_JACK_SWITCH:
            sense(pins->tip);
            drive(pins->ring, false);
            break;
        case MC_JACK_DUAL_SWITCH:
            sense(pins->tip);
            sense(pins->ring);
            break;
        case MC_JACK_EXPRESSION:
            drive(pins->ring, true);
            gpio_init(pins->tip);
            expression_pin = pins->tip;
            break;
        case MC_JACK_EXPRESSION_REVERSED:
        default:
            drive(pins->tip, true);
            gpio_init(pins->ring);
            expression_pin = pins->ring;
            break;
    }
    mc_expression_inputs_route(jack, expression_pin);
}

void mc_jacks_apply(const McJackMode modes[MC_JACKS]) {
    for (unsigned jack = 0; jack < MC_JACKS; ++jack) {
        if (configured && applied[jack] == modes[jack]) continue;
        applied[jack] = modes[jack];
        apply_jack(jack, modes[jack]);
    }
    configured = true;
}

uint16_t mc_jacks_keys(void) {
    uint16_t keys = 0;
    for (unsigned jack = 0; configured && jack < MC_JACKS; ++jack) {
        const JackPins *pins = &jack_pins[jack];
        const unsigned tip_key = jack * 2u;
        if (applied[jack] != MC_JACK_SWITCH && applied[jack] != MC_JACK_DUAL_SWITCH) continue;
        if (!gpio_get(pins->tip)) keys |= (uint16_t)(1u << tip_key);
        if (applied[jack] == MC_JACK_DUAL_SWITCH && !gpio_get(pins->ring))
            keys |= (uint16_t)(1u << (tip_key + 1u));
    }
    return keys;
}
