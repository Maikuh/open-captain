#ifndef CAPTAIN_CLOCK_H
#define CAPTAIN_CLOCK_H

#include "captain/midi.h"

enum { MC_CLOCK_TICKS_PER_BEAT = 24, MC_CLOCK_TICKS_PER_BAR = 4 * MC_CLOCK_TICKS_PER_BEAT };

typedef enum {
    MC_CLOCK_OFF, MC_CLOCK_SEND_USB, MC_CLOCK_SEND_DIN, MC_CLOCK_SEND_BOTH,
    MC_CLOCK_FOLLOW_USB, MC_CLOCK_FOLLOW_DIN, MC_CLOCK_MODE_COUNT
} McClockMode;

typedef struct {
    McClockMode mode;
    uint32_t now_us, local_beat_us, beat_at_us, pulse_us, beats;
    uint32_t next_tick_us, last_input_us, sample_start_us, input_period_us, ticks, bar_at_tick;
    uint8_t fraction, phase, samples, bar_phase;
    bool sending, input_seen, transport_stopped;
} McClock;

unsigned mc_clock_outputs(McClockMode mode);
McPort mc_clock_input(McClockMode mode);
void mc_clock_set_mode(McClock *clock, McClockMode mode);
void mc_clock_input_lost(McClock *clock);
void mc_clock_receive(McClock *clock, uint8_t status);
bool mc_clock_poll(McClock *clock, uint32_t now_us);
unsigned mc_clock_bpm(const McClock *clock);
bool mc_clock_beat_lit(const McClock *clock);
/* Position within the current beat, from 0 up to MC_BEAT_PHASES. Divisible by the three LEDs in a ring. */
#define MC_BEAT_PHASES 1200u
unsigned mc_clock_beat_phase(const McClock *clock);
uint32_t mc_tempo_pulse_us(uint32_t beat_us);

#endif
