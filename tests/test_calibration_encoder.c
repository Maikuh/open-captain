/* The calibration wizard on EXP/SW, which has an encoder and no footswitches of its own. */
#include "hardware.h"
#include "pico/stdlib.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef enum { PUSH, HOLD, TURN } Move;
typedef struct { Move move; uint16_t pedal; const char *title, *prompt; } Step;

static const Step *steps;
static unsigned step_count, step, saves;
static uint32_t now, started_at;
static bool turned, routed[MC_EXPRESSION_INPUTS];
static char title[28], prompt[40];

absolute_time_t get_absolute_time(void) { return now; }
uint32_t to_ms_since_boot(absolute_time_t time) { return (uint32_t)time; }
void sleep_ms(uint32_t ms) { now += ms; }
bool mc_expression_inputs_routed(unsigned input) { return routed[input]; }

/* Every step starts released for 60 ms. The opening press of the menu is still held in the first one. */
bool mc_board_encoder_pressed(void) {
    assert(now < 100000);
    if (step == step_count) return false;
    const uint32_t elapsed = now - started_at;
    if (!step && elapsed < 40) return true;
    const uint32_t length = steps[step].move == HOLD ? 800 : 100;
    return steps[step].move != TURN && elapsed >= 100 && elapsed < 100 + length;
}

int mc_board_encoder_step(void) {
    if (step == step_count || steps[step].move != TURN || turned || now - started_at < 100) return 0;
    turned = true;
    return 1;
}

static void service(void) {
    if (step == step_count) return;
    if (now - started_at == 99) {
        assert(!strcmp(title, steps[step].title));
        assert(!steps[step].prompt || !strcmp(prompt, steps[step].prompt));
    }
    if (now - started_at >= (steps[step].move == HOLD ? 1000u : 300u)) {
        ++step;
        started_at = now;
        turned = false;
    }
}

uint16_t mc_board_keys(void) { return 0; }
uint16_t mc_board_expression_raw(unsigned input) {
    (void)input;
    return steps[step].pedal;
}

void mc_display_calibration(const char *new_title, const char *new_prompt, const char *controls) {
    (void)controls;
    snprintf(title, sizeof(title), "%s", new_title);
    snprintf(prompt, sizeof(prompt), "%s", new_prompt);
}

bool mc_storage_save_calibration(const McExpressionCalibration calibration[MC_EXPRESSION_INPUTS]) {
    (void)calibration;
    ++saves;
    return true;
}

static void run(const Step *script, unsigned count, McExpressionCalibration calibration[2], bool writable) {
    steps = script;
    step_count = count;
    step = saves = 0;
    turned = false;
    now = started_at = 1000;
    mc_calibration_run(calibration, writable, service);
    assert(step + 1 == count);
}
#define RUN(script, calibration, writable) run(script, sizeof(script) / sizeof((script)[0]), calibration, writable)

int main(void) {
    McExpressionCalibration calibration[2] = {{0}, {0}};
    routed[1] = true;
    const Step capture[] = {
        {TURN, 0, "EXP 2", "Turn for the other jack"},
        {PUSH, 0, "EXP 1", "Set jack to Expression"},
        {TURN, 0, "EXP 1", NULL},
        {PUSH, 0, "EXP 2", NULL},
        {PUSH, 600, "EXP 2 HEEL", "Set pedal to heel"},
        {PUSH, 620, "EXP 2 TOE", "Set pedal to toe"},
        {PUSH, 3200, "EXP 2 TOE", "Range too small"},
        {HOLD, 0, "EXP 2 SAVED", NULL},
    };
    RUN(capture, calibration, true);
    assert(saves == 1 && calibration[1].heel == 600 && calibration[1].toe == 3200 && !calibration[0].heel);

    const Step reset[] = {
        {PUSH, 0, "EXP 2", NULL}, {TURN, 0, "EXP 2 HEEL", NULL}, {HOLD, 0, "EXP 2 RESET", "Clear saved range"},
        {TURN, 0, "EXP 2 HEEL", NULL}, {PUSH, 0, "EXP 2 RESET", NULL}, {HOLD, 0, "EXP 2 RESET", "Using default range"},
    };
    RUN(reset, calibration, true);
    assert(saves == 1 && !calibration[1].heel && !calibration[1].toe);

    const Step no_drive[] = {{HOLD, 0, "Setup drive needed", NULL}};
    RUN(no_drive, calibration, false);
    puts("Encoder calibration checks passed");
    return 0;
}
