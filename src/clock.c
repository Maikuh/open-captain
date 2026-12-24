#include "captain/clock.h"

enum { INPUT_SAMPLES = 12, INPUT_TIMEOUT_US = 500000,
       MIN_TICK_US = 5000, MAX_TICK_US = 125000, DEFAULT_BEAT_US = 500000 };

unsigned mc_clock_outputs(McClockMode mode) {
    switch (mode) {
        case MC_CLOCK_SEND_USB: return 1u << MC_USB;
        case MC_CLOCK_SEND_DIN: return 1u << MC_DIN;
        case MC_CLOCK_SEND_BOTH: return (1u << MC_USB) | (1u << MC_DIN);
        default: return 0;
    }
}

McPort mc_clock_input(McClockMode mode) {
    if (mode == MC_CLOCK_FOLLOW_USB) return MC_USB;
    if (mode == MC_CLOCK_FOLLOW_DIN) return MC_DIN;
    return MC_PORTS;
}

void mc_clock_set_mode(McClock *clock, McClockMode mode) {
    *clock = (McClock){.mode = mode, .now_us = clock->now_us,
                       .local_beat_us = clock->local_beat_us};
}

void mc_clock_input_lost(McClock *clock) {
    clock->input_seen = false;
    clock->pulse_us = 0;
    clock->input_period_us = 0;
    clock->phase = clock->samples = clock->bar_phase = 0;
}

static uint32_t local_beat(const McClock *clock) {
    return clock->local_beat_us ? clock->local_beat_us : DEFAULT_BEAT_US;
}

static uint32_t beat_period(const McClock *clock) {
    return mc_clock_outputs(clock->mode) ? local_beat(clock) : clock->input_period_us * MC_CLOCK_TICKS_PER_BEAT;
}

uint32_t mc_tempo_pulse_us(uint32_t beat_us) {
    const uint32_t duration = beat_us / 5u;
    if (!beat_us) return 0;
    if (duration < 25000u) return 25000u;
    return duration > 100000u ? 100000u : duration;
}

static void beat_tick(McClock *clock) {
    ++clock->ticks;
    if (!clock->transport_stopped) {
        if (!clock->bar_phase) clock->bar_at_tick = clock->ticks;
        clock->bar_phase = (uint8_t)((clock->bar_phase + 1u) % MC_CLOCK_TICKS_PER_BAR);
    }
    if (!clock->phase) {
        ++clock->beats;
        clock->beat_at_us = clock->now_us;
        clock->pulse_us = mc_tempo_pulse_us(beat_period(clock));
    }
    clock->phase = (uint8_t)((clock->phase + 1u) % MC_CLOCK_TICKS_PER_BEAT);
}

void mc_clock_receive(McClock *clock, uint8_t status) {
    if (status == 0xfa) {
        clock->phase = clock->bar_phase = 0;
        clock->transport_stopped = false;
        return;
    }
    if (status == 0xfb || status == 0xfc) {
        clock->transport_stopped = status == 0xfc;
        return;
    }
    if (status != 0xf8) return;

    const uint32_t now = clock->now_us;
    if (!clock->input_seen) {
        clock->input_seen = true;
        clock->sample_start_us = now;
    } else if (++clock->samples == INPUT_SAMPLES) {
        /* Count every pulse, including pulses in the same USB transfer. */
        const uint32_t period = (now - clock->sample_start_us + INPUT_SAMPLES / 2u) / INPUT_SAMPLES;
        if (period >= MIN_TICK_US && period <= MAX_TICK_US) {
            const uint32_t old = clock->input_period_us;
            const uint32_t difference = old > period ? old - period : period - old;
            clock->input_period_us = difference < old / 10u ? (old + period + 1u) / 2u : period;
        } else clock->input_period_us = 0;
        clock->sample_start_us = now;
        clock->samples = 0;
    }
    clock->last_input_us = now;
    beat_tick(clock);
}

bool mc_clock_poll(McClock *clock, uint32_t now_us) {
    clock->now_us = now_us;
    if (clock->input_seen && now_us - clock->last_input_us >= INPUT_TIMEOUT_US)
        mc_clock_input_lost(clock);
    if (!mc_clock_outputs(clock->mode)) return false;

    if (!clock->sending) {
        clock->next_tick_us = now_us;
        clock->sending = true;
    }
    const uint32_t late = now_us - clock->next_tick_us;
    if (late >= UINT32_C(0x80000000)) return false;
    const uint32_t beat = local_beat(clock);
    const uint32_t tick = beat / MC_CLOCK_TICKS_PER_BEAT;
    /* After a stall, resume the cadence without emitting a burst of late ticks. */
    if (late >= tick) clock->next_tick_us = now_us;
    const unsigned fraction = clock->fraction + beat % MC_CLOCK_TICKS_PER_BEAT;
    clock->fraction = (uint8_t)(fraction % MC_CLOCK_TICKS_PER_BEAT);
    clock->next_tick_us += tick + fraction / MC_CLOCK_TICKS_PER_BEAT;
    beat_tick(clock);
    return true;
}

unsigned mc_clock_bpm(const McClock *clock) {
    const uint32_t beat = beat_period(clock);
    return beat ? (60000000u + beat / 2u) / beat : 0;
}

bool mc_clock_beat_lit(const McClock *clock) {
    return clock->now_us - clock->beat_at_us < clock->pulse_us;
}

unsigned mc_clock_beat_phase(const McClock *clock) {
    const uint32_t beat_ms = beat_period(clock) / 1000u;
    return beat_ms ? (clock->now_us - clock->beat_at_us) / 1000u % beat_ms * MC_BEAT_PHASES / beat_ms : 0;
}
