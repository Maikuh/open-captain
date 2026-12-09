#include "hardware.h"

#include "pico/stdlib.h"

#include <stdio.h>
#include <string.h>

static uint16_t wait_control(uint16_t allowed, void (*service)(void)) {
    enum { ENCODER_HELD = 1u << MC_KEYS, DEBOUNCE_MS = 25 };
    uint16_t previous = UINT16_MAX;
    uint32_t changed = 0;
    bool released = false;
    for (;;) {
        service();
        const uint32_t now = to_ms_since_boot(get_absolute_time());
        const uint16_t keys = mc_board_keys() | (mc_board_encoder_pressed() ? ENCODER_HELD : 0);
        if (keys != previous) {
            previous = keys;
            changed = now;
        } else if (now - changed >= DEBOUNCE_MS) {
            if (!keys) released = true;
            else if (released && (keys & allowed) == keys && !(keys & (keys - 1u))) return keys;
        }
        sleep_ms(1);
    }
}

static bool capture(unsigned input, uint16_t *value, void (*service)(void)) {
    enum { SAMPLES = 16, MAX_ADC_SPREAD = 48 };
    unsigned sum = 0, minimum = MC_EXPRESSION_ADC_MAX, maximum = 0;
    for (unsigned i = 0; i < SAMPLES; ++i) {
        const uint16_t sample = mc_board_expression_raw(input);
        sum += sample;
        if (sample < minimum) minimum = sample;
        if (sample > maximum) maximum = sample;
        service();
        sleep_ms(2);
    }
    if (maximum - minimum > MAX_ADC_SPREAD) return false;
    *value = (uint16_t)((sum + SAMPLES / 2u) / SAMPLES);
    return true;
}

static void show(unsigned input, const char *stage, const char *prompt, const char *controls) {
    char title[28];
    snprintf(title, sizeof(title), "EXP %u %s", input + 1u, stage);
    mc_display_calibration(title, prompt, controls);
}

/* The current calibration is used until both endpoints have been captured and saved. */
static bool save(unsigned input, McExpressionCalibration replacement,
                 McExpressionCalibration calibration[MC_EXPRESSION_INPUTS], void (*service)(void)) {
    McExpressionCalibration next[MC_EXPRESSION_INPUTS];
    memcpy(next, calibration, sizeof(next));
    next[input] = replacement;
    if (!mc_storage_save_calibration(next)) {
        show(input, "SAVE FAILED", "Check setup drive", "A MENU  " MC_BOARD_BACK_LABEL " PLAY");
    } else {
        calibration[input] = replacement;
        if (mc_expression_calibrated(replacement))
            show(input, "SAVED", "Heel 0%  Toe 100%", "A MENU  " MC_BOARD_BACK_LABEL " PLAY");
        else show(input, "RESET", "Using default range", "A MENU  " MC_BOARD_BACK_LABEL " PLAY");
    }
    return wait_control(MC_KEY_A | MC_BOARD_BACK_KEY, service) == MC_BOARD_BACK_KEY;
}

static bool calibrate(unsigned input, McExpressionCalibration calibration[MC_EXPRESSION_INPUTS],
                      void (*service)(void)) {
    McExpressionCalibration next = {0};
    const bool can_reset = mc_expression_calibrated(calibration[input]);
    const uint16_t actions = MC_KEY_A | MC_BOARD_BACK_KEY | (can_reset ? MC_KEY_B : 0);
    const char *const heel_keys = can_reset ? "A CAPTURE  B RESET  " MC_BOARD_BACK_LABEL " BACK" : "A CAPTURE  " MC_BOARD_BACK_LABEL " BACK";
    const char *prompt = "Set pedal to heel";
    for (;;) {
        show(input, "HEEL", prompt, heel_keys);
        const uint16_t key = wait_control(actions, service);
        if (key == MC_BOARD_BACK_KEY) return false;
        if (key == MC_KEY_B) {
            show(input, "RESET", "Clear saved range", "A CONFIRM  " MC_BOARD_BACK_LABEL " BACK");
            if (wait_control(MC_KEY_A | MC_BOARD_BACK_KEY, service) == MC_KEY_A)
                return save(input, next, calibration, service);
            prompt = "Set pedal to heel";
        } else if (capture(input, &next.heel, service)) break;
        else prompt = "Hold pedal still";
    }

    prompt = "Set pedal to toe";
    for (;;) {
        show(input, "TOE", prompt, "A CAPTURE  " MC_BOARD_BACK_LABEL " BACK");
        if (wait_control(MC_KEY_A | MC_BOARD_BACK_KEY, service) == MC_BOARD_BACK_KEY) return false;
        if (!capture(input, &next.toe, service)) {
            prompt = "Hold pedal still";
            continue;
        }
        if (mc_expression_calibrated(next)) return save(input, next, calibration, service);
        prompt = "Range too small";
    }
}

void mc_calibration_run(McExpressionCalibration calibration[MC_EXPRESSION_INPUTS], bool writable,
                        void (*service)(void)) {
    if (!writable) {
        mc_display_calibration("Setup drive needed", "Hold 1 and " MC_BOARD_BACK_LABEL " at boot", MC_BOARD_BACK_LABEL " PLAY");
        (void)wait_control(MC_BOARD_BACK_KEY, service);
        return;
    }
    for (;;) {
        mc_display_calibration("Calibrate pedal", "1 EXP 1   2 EXP 2", MC_BOARD_BACK_LABEL " PLAY");
        const uint16_t key = wait_control(MC_KEY_1 | MC_KEY_2 | MC_BOARD_BACK_KEY, service);
        if (key == MC_BOARD_BACK_KEY || calibrate(key == MC_KEY_2 ? 1u : 0u, calibration, service)) return;
    }
}
