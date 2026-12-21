#include "hardware.h"
#include "pico/stdlib.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct { uint16_t key, pedal; bool shaky; const char *title, *prompt; } Step;

static const Step *steps;
static unsigned step_count, step, saves;
static uint32_t now, pressed_at;
static bool save_fails, reading_high;
static char title[28], prompt[40];

absolute_time_t get_absolute_time(void) { return now; }
uint32_t to_ms_since_boot(absolute_time_t time) { return (uint32_t)time; }
void sleep_ms(uint32_t ms) { now += ms; }
bool mc_board_encoder_pressed(void) { return false; }

/* Each step releases all keys, checks the screen, then holds its key past the debounce. */
uint16_t mc_board_keys(void) {
    assert(now < 100000);
    if (step == step_count) return 0;
    const uint32_t held = now - pressed_at;
    if (held < 50) return 0;
    if (held == 50) {
        assert(!steps[step].title || !strcmp(title, steps[step].title));
        assert(!steps[step].prompt || !strcmp(prompt, steps[step].prompt));
    }
    return steps[step].key;
}

static void service(void) {
    if (step < step_count && now - pressed_at >= 120) {
        ++step;
        pressed_at = now;
    }
}

uint16_t mc_board_expression_raw(unsigned input) {
    (void)input;
    reading_high = !reading_high;
    return (uint16_t)(steps[step].pedal + (steps[step].shaky && reading_high ? 200 : 0));
}

void mc_display_calibration(const char *new_title, const char *new_prompt, const char *controls) {
    (void)controls;
    snprintf(title, sizeof(title), "%s", new_title);
    snprintf(prompt, sizeof(prompt), "%s", new_prompt);
}

bool mc_storage_save_calibration(const McExpressionCalibration calibration[MC_EXPRESSION_INPUTS]) {
    (void)calibration;
    if (save_fails) return false;
    ++saves;
    return true;
}

static void run(const Step *script, unsigned count, McExpressionCalibration calibration[2], bool writable) {
    steps = script;
    step_count = count;
    step = saves = 0;
    now = pressed_at = 1000;
    mc_calibration_run(calibration, writable, service);
    assert(step + 1 == count);
}
#define RUN(script, calibration, writable) run(script, sizeof(script) / sizeof((script)[0]), calibration, writable)

int main(void) {
    McExpressionCalibration calibration[2] = {{0}, {0}};
    const Step capture[] = {
        {MC_KEY_2, 0, false, "Calibrate pedal", NULL},
        {MC_KEY_A, 600, true, "EXP 2 HEEL", "Set pedal to heel"},
        {MC_KEY_A, 600, false, "EXP 2 HEEL", "Hold pedal still"},
        {MC_KEY_A, 620, false, "EXP 2 TOE", "Set pedal to toe"},
        {MC_KEY_A, 3200, false, "EXP 2 TOE", "Range too small"},
        {MC_KEY_E, 0, false, "EXP 2 SAVED", NULL},
    };
    RUN(capture, calibration, true);
    assert(saves == 1 && calibration[1].heel == 600 && calibration[1].toe == 3200 && !calibration[0].heel);

    const Step cancel[] = {
        {MC_KEY_2, 0, false, NULL, NULL}, {MC_KEY_A, 1000, false, NULL, NULL},
        {MC_KEY_E, 0, false, "EXP 2 TOE", NULL}, {MC_KEY_E, 0, false, "Calibrate pedal", NULL},
    };
    RUN(cancel, calibration, true);
    assert(!saves && calibration[1].heel == 600);

    const Step reset[] = {
        {MC_KEY_2, 0, false, NULL, NULL}, {MC_KEY_B, 0, false, "EXP 2 HEEL", NULL},
        {MC_KEY_A, 0, false, "EXP 2 RESET", "Clear saved range"}, {MC_KEY_E, 0, false, NULL, NULL},
    };
    save_fails = true;
    RUN(reset, calibration, true);
    assert(!strcmp(title, "EXP 2 SAVE FAILED") && calibration[1].heel == 600);
    save_fails = false;
    RUN(reset, calibration, true);
    assert(!strcmp(title, "EXP 2 RESET") && saves == 1 && !calibration[1].heel && !calibration[1].toe);

    const Step no_drive[] = {{MC_KEY_E, 0, false, "Setup drive needed", NULL}};
    RUN(no_drive, calibration, false);
    puts("Calibration wizard checks passed");
    return 0;
}
