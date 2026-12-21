#include "captain/led_timing.h"

enum { PIXEL_US = 30, RESET_US = 300 };

bool mc_led_ready(const McLedTiming *timing, uint32_t now_us) {
    return now_us - timing->sent_at >= timing->duration;
}

void mc_led_sent(McLedTiming *timing, uint32_t now_us, unsigned pixels) {
    timing->sent_at = now_us;
    timing->duration = pixels * PIXEL_US + RESET_US;
}
