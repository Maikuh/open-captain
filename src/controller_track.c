#include "controller_internal.h"

#include <stdio.h>
#include <string.h>

static void finish_recording(McController *mc, uint32_t duration);

/* The last row is kept for the end marker that a saved track carries. */
void ctl_remember_recording(McController *mc, const uint8_t *bytes, unsigned length) {
    if (mc->view.track_state != MC_TRACK_RECORDING) return;
    if (mc->track_size == MC_TRACK_ROWS - 1u) {
        finish_recording(mc, mc->view.track_fixed ? mc->loop_record_duration : mc->now - mc->track_started);
        if (!mc->view.track_unsaved) snprintf(mc->view.action, sizeof(mc->view.action), "Track full: saved");
        mc->dirty = true;
        return;
    }
    McTrackRow *row = &mc->track_rows[mc->track_size++];
    row->at = mc->view.track_fixed ? (mc->clock.ticks - mc->loop_started) * mc->loop_record_duration / mc->loop_ticks :
              mc->now - mc->track_started;
    row->size = (uint8_t)length;
    memcpy(row->bytes, bytes, length);
}

static void release_loop_notes(McController *mc) {
    for (unsigned channel = 0; channel < 16; ++channel) {
        if (mc->loop_sustain & (1u << channel)) ctl_cc_out(mc, channel + 1, 64, 0);
        for (unsigned group = 0; group < 16; ++group) {
            uint8_t notes = mc->loop_notes[channel][group];
            for (unsigned bit = 0; notes; ++bit, notes >>= 1) {
                if (notes & 1u) {
                    const uint8_t off[] = {(uint8_t)(0x80u | channel), (uint8_t)(group * 8u + bit), 0};
                    ctl_out(mc, off, sizeof(off));
                }
            }
        }
    }
    memset(mc->loop_notes, 0, sizeof(mc->loop_notes));
    mc->loop_sustain = 0;
}

void ctl_stop_track(McController *mc) {
    if (mc->view.track_loop) release_loop_notes(mc);
    mc->view.track_loop = false;
    mc->view.track_fixed = false;
    mc->loop_record_duration = 0;
    mc->view.track_state = MC_TRACK_IDLE;
    mc->dirty = true;
}

void ctl_requeue_loop(McController *mc) {
    if (mc->view.track_fixed && mc->view.track_state == MC_TRACK_RECORDING) {
        ctl_stop_track(mc);
        snprintf(mc->view.action, sizeof(mc->view.action), "Recording canceled");
    }
    if (!mc->view.track_loop) return;
    release_loop_notes(mc);
    mc->track_cursor = 0;
    mc->track_queued_at = mc->clock.bar_at_tick;
    mc->view.track_state = MC_TRACK_QUEUED;
    mc->dirty = true;
}

bool ctl_write_take(McController *mc) {
    if (mc_clock_outputs(mc->clock.mode) || !mc->platform.save_track ||
        !mc->platform.save_track(mc->platform.context, mc->view.track, mc->track_rows,
                                 mc->track_size, mc->take_duration)) return false;
    mc->view.track_unsaved = false;
    mc->dirty = true;
    return true;
}

static void finish_recording(McController *mc, uint32_t duration) {
    const bool fixed = mc->view.track_fixed;
    ctl_stop_track(mc);
    const char *result = "Empty take";
    if (!fixed || mc->track_size) {
        mc->take_duration = duration;
        mc->view.track_unsaved = true;
        if (mc_clock_outputs(mc->clock.mode)) result = "Take unsaved";
        else result = ctl_write_take(mc) ? (fixed ? "Track saved" : NULL) : "Track save failed";
    }
    if (result) snprintf(mc->view.action, sizeof(mc->view.action), "%s", result);
}

void ctl_capture_clock_pulse(McController *mc) {
    if (!mc->view.track_fixed || mc->clock.transport_stopped) return;
    if (mc->view.track_state == MC_TRACK_ARMED && mc->clock.bar_at_tick != mc->track_queued_at) {
        const unsigned bpm = mc_clock_bpm(&mc->clock);
        const unsigned quarter_notes = mc->loop_ticks / MC_CLOCK_TICKS_PER_BEAT;
        mc->loop_record_duration = 60000u * quarter_notes / (bpm ? bpm : 120u);
        mc->loop_started = mc->clock.bar_at_tick;
        mc->view.track_state = MC_TRACK_RECORDING;
        mc->dirty = true;
    } else if (mc->view.track_state == MC_TRACK_RECORDING && mc->clock.ticks - mc->loop_started >= mc->loop_ticks) {
        finish_recording(mc, mc->loop_record_duration);
    }
}

static void show_clock_tempo(McController *mc, unsigned bpm) {
    if (mc->view.bpm != bpm) {
        mc->view.bpm = bpm;
        mc->dirty = true;
    }
}

McPort ctl_clock_input(const McController *mc) {
    const McPort input = mc_clock_input(mc->clock.mode);
    return input == MC_DIN ? mc_view_midi_port(&mc->view) : input;
}

void mc_controller_set_settings(McController *mc, McSettings settings) {
    settings.wireless = settings.wireless && mc->view.radio_available;
    if (mc->view.settings.wireless != settings.wireless) {
        mc_controller_midi_reset(mc, MC_DIN);
        mc_controller_midi_reset(mc, MC_RADIO);
    }
    if ((mc->view.track_fixed || mc->view.track_loop || mc->view.track_state == MC_TRACK_QUEUED) &&
        (mc->clock.mode != settings.clock_mode || mc->view.settings.track_start != settings.track_start)) {
        ctl_stop_track(mc);
    }
    if (mc->clock.mode != settings.clock_mode) {
        mc_clock_set_mode(&mc->clock, settings.clock_mode);
        show_clock_tempo(mc, mc_clock_bpm(&mc->clock));
    }
    mc->view.settings = settings;
    mc->dirty = true;
}

void mc_controller_clock_poll(McController *mc, uint32_t now_us) {
    const bool input_seen = mc->clock.input_seen;
    if (mc_clock_poll(&mc->clock, now_us)) {
        if (mc->platform.midi) {
            const uint8_t tick = 0xf8;
            const unsigned ports = mc_clock_outputs(mc->clock.mode);
            if (ports & (1u << MC_USB)) mc->platform.midi(mc->platform.context, MC_USB, &tick, 1);
            if (ports & (1u << MC_DIN))
                mc->platform.midi(mc->platform.context, mc_view_midi_port(&mc->view), &tick, 1);
        }
        ctl_capture_clock_pulse(mc);
    }
    if (input_seen && !mc->clock.input_seen) ctl_requeue_loop(mc);
    if (mc->clock.mode != MC_CLOCK_OFF) show_clock_tempo(mc, mc_clock_bpm(&mc->clock));
}

void ctl_local_tap(McController *mc, uint32_t elapsed_ms) {
    mc->clock.local_beat_us = elapsed_ms * 1000u;
    if (mc->clock.mode == MC_CLOCK_OFF) show_clock_tempo(mc, 60000u / elapsed_ms);
}

static void prepare_loop(McController *mc, unsigned bars) {
    if (mc->clock.mode == MC_CLOCK_OFF) {
        snprintf(mc->view.action, sizeof(mc->view.action), "Enable MIDI Clock");
        return;
    }
    const uint32_t duration = mc->track_rows[mc->track_size - 1].at;
    if (!duration || (mc->track_size == 1 && !mc->track_rows[0].size)) {
        snprintf(mc->view.action, sizeof(mc->view.action), "Empty track loop");
        return;
    }
    mc->loop_ticks = bars * MC_CLOCK_TICKS_PER_BAR;
    for (unsigned i = 0; i < mc->track_size; ++i) {
        McTrackRow *row = &mc->track_rows[i];
        if (row->size && row->bytes[0] < 0x80) {
            snprintf(mc->view.action, sizeof(mc->view.action), "Loop needs MIDI track");
            return;
        }
        const uint32_t tick = (uint32_t)(((uint64_t)row->at * mc->loop_ticks + duration / 2u) / duration);
        row->at = tick < mc->loop_ticks ? tick : mc->loop_ticks - 1u;
    }
    mc->view.track_loop = true;
    ctl_requeue_loop(mc);
}

void ctl_track_action(McController *mc, McValueOp op, unsigned value) {
    if (mc->view.track_unsaved) {
        snprintf(mc->view.action, sizeof(mc->view.action), "Unsaved Take: open menu");
        mc->dirty = true;
        return;
    }
    if (mc->view.track_state == MC_TRACK_RECORDING && op != MC_RECORD) {
        if (op == MC_RECORD_LOOP && mc->view.track_fixed) return;
        if (mc->view.track_fixed) ctl_stop_track(mc);
        else {
            finish_recording(mc, mc->now - mc->track_started);
            if (mc->view.track_unsaved) return;
        }
    }
    switch (op) {
        case MC_INC:
        case MC_DEC: {
            unsigned track = mc->view.track - 1;
            for (unsigned i = 0; mc->platform.has_track && i < MC_TRACKS - 1; ++i) {
                track = (track + (op == MC_INC ? 1 : MC_TRACKS - 1)) % MC_TRACKS;
                if (mc->platform.has_track(mc->platform.context, track + 1)) {
                    mc->view.track = track + 1;
                    ctl_stop_track(mc);
                    break;
                }
            }
            break;
        }
        case MC_SET:
            if (value && value <= MC_TRACKS && mc->platform.has_track &&
                mc->platform.has_track(mc->platform.context, value)) {
                mc->view.track = value;
                ctl_stop_track(mc);
            }
            break;
        case MC_PLAY:
            ctl_stop_track(mc);
            if (mc->platform.load_track) {
                unsigned size = MC_TRACK_ROWS;
                if (mc->platform.load_track(mc->platform.context, mc->view.track, mc->track_rows, &size)
                    && size && size <= MC_TRACK_ROWS) {
                    mc->track_size = size;
                    mc->track_cursor = 0;
                    const McTrackStart mode = mc->view.settings.track_start;
                    if (mode >= MC_TRACK_LOOP_1_BAR) {
                        prepare_loop(mc, 1u << (mode - MC_TRACK_LOOP_1_BAR));
                    } else if (mode == MC_TRACK_START_NEXT_BEAT && mc->clock.mode != MC_CLOCK_OFF) {
                        mc->track_queued_at = mc->clock.beats;
                        mc->view.track_state = MC_TRACK_QUEUED;
                    } else {
                        mc->track_started = mc->now;
                        mc->view.track_state = MC_TRACK_PLAYING;
                    }
                } else {
                    snprintf(mc->view.action, sizeof(mc->view.action), "Track unavailable");
                }
            }
            break;
        case MC_RECORD:
            if (mc->view.track_state == MC_TRACK_RECORDING) break;
            ctl_stop_track(mc);
            mc->track_size = 0;
            mc->track_started = mc->now;
            mc->view.track_state = MC_TRACK_RECORDING;
            break;
        case MC_RECORD_LOOP: {
            if (mc->view.track_state == MC_TRACK_ARMED) break;
            ctl_stop_track(mc);
            const McTrackStart mode = mc->view.settings.track_start;
            if (mc->clock.mode == MC_CLOCK_OFF || mode < MC_TRACK_LOOP_1_BAR) {
                snprintf(mc->view.action, sizeof(mc->view.action), "Choose clock and loop mode");
                break;
            }
            mc->loop_ticks = MC_CLOCK_TICKS_PER_BAR << (mode - MC_TRACK_LOOP_1_BAR);
            mc->track_size = 0;
            mc->track_queued_at = mc->clock.bar_at_tick;
            mc->view.track_fixed = true;
            mc->view.track_state = MC_TRACK_ARMED;
            break;
        }
        case MC_STOP: ctl_stop_track(mc); break;
        default: break;
    }
    mc->dirty = true;
}

static void play_loop_midi(McController *mc, const McTrackRow *row) {
    const unsigned type = row->bytes[0] & 0xf0u;
    const unsigned channel = row->bytes[0] & 0x0fu;
    if (row->size == 3 && (type == 0x80 || type == 0x90)) {
        const unsigned note = row->bytes[1];
        uint8_t *group = &mc->loop_notes[channel][note / 8u];
        const unsigned bit = 1u << (note % 8u);
        if (type == 0x90 && row->bytes[2]) *group |= bit;
        else *group &= ~bit;
    } else if (row->size == 3 && type == 0xb0 && row->bytes[1] == 64) {
        if (row->bytes[2] >= 64) mc->loop_sustain |= 1u << channel;
        else mc->loop_sustain &= ~(1u << channel);
    }
    ctl_out(mc, row->bytes, row->size);
}

void ctl_play_track(McController *mc) {
    const bool loop = mc->view.track_loop;
    const uint32_t boundary = loop ? mc->clock.bar_at_tick : mc->clock.beats;
    if (mc->view.track_state == MC_TRACK_QUEUED && boundary != mc->track_queued_at &&
        (!loop || !mc->clock.transport_stopped)) {
        mc->track_started = mc->now;
        mc->loop_started = boundary;
        mc->view.track_state = MC_TRACK_PLAYING;
        mc->dirty = true;
    }
    uint32_t elapsed = mc->now - mc->track_started;
    if (loop && mc->view.track_state == MC_TRACK_PLAYING) {
        elapsed = mc->clock.ticks - mc->loop_started;
        if (elapsed >= mc->loop_ticks) {
            release_loop_notes(mc);
            const uint32_t phase = elapsed % mc->loop_ticks;
            mc->loop_started += elapsed - phase;
            elapsed = phase;
            mc->track_cursor = 0;
        }
    }
    unsigned budget = 16;
    while (mc->view.track_state == MC_TRACK_PLAYING && budget--) {
        if (mc->track_cursor == mc->track_size) {
            if (!loop) ctl_stop_track(mc);
            break;
        }
        const McTrackRow *row = &mc->track_rows[mc->track_cursor];
        if (elapsed < row->at) break;
        ++mc->track_cursor;
        if (!row->size) continue;
        if (loop) play_loop_midi(mc, row);
        else if (row->bytes[0] >= 0x80) ctl_out(mc, row->bytes, row->size);
        else if (row->size == 3 && row->bytes[0] < MC_KEYS &&
                 row->bytes[1] < MC_EVENTS && row->bytes[2] < MC_STEPS) {
            const unsigned index = row->bytes[0];
            mc->keys[index].step = (uint8_t)(row->bytes[2] % mc->view.page->keys[index].steps);
            ctl_action(mc, index, row->bytes[1]);
        }
    }
}

void ctl_track_panic(McController *mc) {
    mc->view.track_loop = false;
    memset(mc->loop_notes, 0, sizeof(mc->loop_notes));
    mc->loop_sustain = 0;
    ctl_stop_track(mc);
}
