#include "hardware.h"
#include "hardware/gpio.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef enum { FLOATING, PULL_UP, PULL_DOWN } Pull;
typedef struct {
    Pull pull;
    bool output, level, weak, grounded;
} Pin;

static Pin pins[30];
static int routed[MC_EXPRESSION_INPUTS] = {-1, -1};

void gpio_init(unsigned pin) { pins[pin] = (Pin){.grounded = pins[pin].grounded}; }
void gpio_pull_up(unsigned pin) { pins[pin].pull = PULL_UP; }
void gpio_pull_down(unsigned pin) { pins[pin].pull = PULL_DOWN; }
void gpio_disable_pulls(unsigned pin) { pins[pin].pull = FLOATING; }
void gpio_put(unsigned pin, bool value) { pins[pin].level = value; }
void gpio_set_dir(unsigned pin, bool out) { pins[pin].output = out; }
void gpio_set_drive_strength(unsigned pin, enum gpio_drive_strength strength) {
    pins[pin].weak = strength == GPIO_DRIVE_STRENGTH_2MA;
}
bool gpio_get(unsigned pin) {
    if (pins[pin].output) return pins[pin].level;
    return !pins[pin].grounded && pins[pin].pull == PULL_UP;
}
void mc_expression_inputs_route(unsigned input, int pin) { routed[input] = pin; }

static void apply(McJackMode first, McJackMode second) {
    const McJackMode modes[MC_JACKS] = {first, second};
    mc_jacks_apply(modes);
}

static bool driven(unsigned pin, bool level) {
    return pins[pin].output && pins[pin].level == level && pins[pin].weak;
}

static void test_switch_modes(void) {
    assert(!mc_jacks_keys());
    apply(MC_JACK_SWITCH, MC_JACK_DUAL_SWITCH);
    assert(pins[26].pull == PULL_UP && driven(27, false));
    assert(pins[29].pull == PULL_UP && pins[28].pull == PULL_UP && !pins[28].output);
    assert(routed[0] < 0 && routed[1] < 0 && !mc_jacks_keys());

    pins[26].grounded = pins[27].grounded = true; /* A TS plug grounds the ring contact. */
    assert(mc_jacks_keys() == MC_KEY_1);
    pins[26].grounded = false;
    pins[28].grounded = true;
    assert(mc_jacks_keys() == MC_KEY_4);
    pins[29].grounded = true;
    assert(mc_jacks_keys() == (MC_KEY_3 | MC_KEY_4));
    memset(pins, 0, sizeof(pins));
}

static void test_expression_modes(void) {
    apply(MC_JACK_EXPRESSION, MC_JACK_EXPRESSION_REVERSED);
    assert(driven(27, true) && !pins[26].output && routed[0] == 26);
    assert(driven(29, true) && !pins[28].output && routed[1] == 28);
    pins[26].grounded = pins[28].grounded = true;
    assert(!mc_jacks_keys());

    apply(MC_JACK_SWITCH, MC_JACK_EXPRESSION_REVERSED);
    assert(routed[0] < 0 && routed[1] == 28);
    assert(pins[26].pull == PULL_UP && driven(27, false));
}

int main(void) {
    test_switch_modes();
    test_expression_modes();
    puts("Jack checks passed");
    return 0;
}
