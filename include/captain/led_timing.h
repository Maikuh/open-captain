#ifndef CAPTAIN_LED_TIMING_H
#define CAPTAIN_LED_TIMING_H

#include <stdbool.h>
#include <stdint.h>

typedef struct { uint32_t sent_at, duration; } McLedTiming;

/* A WS2812 chain treats data sent before its reset gap as more pixels and drops it. */
bool mc_led_ready(const McLedTiming *timing, uint32_t now_us);
void mc_led_sent(McLedTiming *timing, uint32_t now_us, unsigned pixels);

#endif
