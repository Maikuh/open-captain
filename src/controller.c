#include "captain/controller.h"

#include <stdio.h>
#include <string.h>

enum { DEBOUNCE_MS = 15, TAP_TIMEOUT_MS = 3000, MIDI_FEEDBACK_MS = 3000 };

static int clamp(int value, int low, int high) {
    if (value < low) return low;
    return value > high ? high : value;
}

static bool reached(uint32_t now, uint32_t deadline) {
    return (uint32_t)(now - deadline) < UINT32_C(0x80000000);
}

static void finish_recording(McController *mc, uint32_t duration);

/* The last row is kept for the end marker that a saved track carries. */
static void remember_recording(McController *mc, const uint8_t *bytes, unsigned length) {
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

static void show_midi(McController *mc, const uint8_t *bytes, unsigned length) {
    mc_midi_summary(mc->view.midi_feedback, sizeof(mc->view.midi_feedback), bytes, length);
    mc->midi_feedback_at = mc->now;
    mc->dirty = true;
}

static void out(McController *mc, const uint8_t *bytes, unsigned length) {
    if (!mc->platform.midi) return;
    if (length == 3 && (bytes[0] & 0xf0u) == 0xb0)
        mc->known_cc[bytes[0] & 0x0fu][bytes[1]] = bytes[2];
    mc->platform.midi(mc->platform.context, MC_USB, bytes, length);
    mc->platform.midi(mc->platform.context, mc_view_midi_port(&mc->view), bytes, length);
    if (mc->command_midi) show_midi(mc, bytes, length);
    remember_recording(mc, bytes, length);
}

static void cc_out(McController *mc, unsigned channel, unsigned number, unsigned value) {
    const uint8_t bytes[] = {(uint8_t)(0xb0u | (channel - 1u)), (uint8_t)number, (uint8_t)value};
    out(mc, bytes, sizeof(bytes));
}

static void release_loop_notes(McController *mc) {
    for (unsigned channel = 0; channel < 16; ++channel) {
        if (mc->loop_sustain & (1u << channel)) cc_out(mc, channel + 1, 64, 0);
        for (unsigned group = 0; group < 16; ++group) {
            uint8_t notes = mc->loop_notes[channel][group];
            for (unsigned bit = 0; notes; ++bit, notes >>= 1) {
                if (notes & 1u) {
                    const uint8_t off[] = {(uint8_t)(0x80u | channel), (uint8_t)(group * 8u + bit), 0};
                    out(mc, off, sizeof(off));
                }
            }
        }
    }
    memset(mc->loop_notes, 0, sizeof(mc->loop_notes));
    mc->loop_sustain = 0;
}

static void stop_track(McController *mc) {
    if (mc->view.track_loop) release_loop_notes(mc);
    mc->view.track_loop = false;
    mc->view.track_fixed = false;
    mc->loop_record_duration = 0;
    mc->view.track_state = MC_TRACK_IDLE;
    mc->dirty = true;
}

static void requeue_loop(McController *mc) {
    if (mc->view.track_fixed && mc->view.track_state == MC_TRACK_RECORDING) {
        stop_track(mc);
        snprintf(mc->view.action, sizeof(mc->view.action), "Recording canceled");
    }
    if (!mc->view.track_loop) return;
    release_loop_notes(mc);
    mc->track_cursor = 0;
    mc->track_queued_at = mc->clock.bar_at_tick;
    mc->view.track_state = MC_TRACK_QUEUED;
    mc->dirty = true;
}

static bool write_take(McController *mc) {
    if (mc_clock_outputs(mc->clock.mode) || !mc->platform.save_track ||
        !mc->platform.save_track(mc->platform.context, mc->view.track, mc->track_rows,
                                 mc->track_size, mc->take_duration)) return false;
    mc->view.track_unsaved = false;
    mc->dirty = true;
    return true;
}

static void finish_recording(McController *mc, uint32_t duration) {
    const bool fixed = mc->view.track_fixed;
    stop_track(mc);
    const char *result = "Empty take";
    if (!fixed || mc->track_size) {
        mc->take_duration = duration;
        mc->view.track_unsaved = true;
        if (mc_clock_outputs(mc->clock.mode)) result = "Take unsaved";
        else result = write_take(mc) ? (fixed ? "Track saved" : NULL) : "Track save failed";
    }
    if (result) snprintf(mc->view.action, sizeof(mc->view.action), "%s", result);
}

static void capture_clock_pulse(McController *mc) {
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

static McPort clock_input(const McController *mc) {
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
        stop_track(mc);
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
        capture_clock_pulse(mc);
    }
    if (input_seen && !mc->clock.input_seen) requeue_loop(mc);
    if (mc->clock.mode != MC_CLOCK_OFF) show_clock_tempo(mc, mc_clock_bpm(&mc->clock));
}

static void local_tap(McController *mc, uint32_t elapsed_ms) {
    mc->clock.local_beat_us = elapsed_ms * 1000u;
    if (mc->clock.mode == MC_CLOCK_OFF) show_clock_tempo(mc, 60000u / elapsed_ms);
}

static bool page_load_message(const McController *mc, uint8_t bytes[3]) {
    if (!mc->view.page || !mc->platform.midi) return false;
    const McPageLoadCc cc = mc->view.page->page_load_cc;
    if (!cc.channel) return false;
    bytes[0] = (uint8_t)(0xb0u | (cc.channel - 1u));
    bytes[1] = cc.cc;
    bytes[2] = cc.value;
    return true;
}

void mc_controller_notify_page(const McController *mc, McPort port) {
    uint8_t bytes[3];
    if ((unsigned)port < MC_PORTS && page_load_message(mc, bytes))
        mc->platform.midi(mc->platform.context, port, bytes, sizeof(bytes));
}

static void queue(McController *mc, unsigned command) {
    if (!command) return;
    if (mc->view.page->commands[command].opcode == MC_CMD_PANIC) {
        mc->read_job = mc->write_job;
        mc->delay_pending = false;
        mc->pending_page = MC_NO_PAGE;
    }
    const uint8_t next = (uint8_t)((mc->write_job + 1u) % MC_QUEUE);
    if (next == mc->read_job) {
        ++mc->dropped_jobs;
        return;
    }
    mc->jobs[mc->write_job] = (uint16_t)command;
    mc->write_job = next;
}

static int expression_cc(const McExpression *exp, unsigned position) {
    const int span = (int)exp->max - exp->min;
    if (exp->curve == MC_EXP_SLOW) return exp->min + span * (int)(position * position) / (127 * 127);
    if (exp->curve == MC_EXP_FAST) {
        const unsigned remaining = 127u - position;
        return exp->min + span * (int)(127u * 127u - remaining * remaining) / (127 * 127);
    }
    return exp->min + span * (int)position / 127;
}

static int pickup_side(const McController *mc, unsigned index, unsigned position) {
    const McExpression *exp = &mc->expressions[index];
    if (!exp->pickup || !exp->channel || exp->min == exp->max || position > 127) return 0;
    const int known = mc->known_cc[exp->channel - 1][exp->cc];
    if (known > 127) return 0;
    const bool reverse = exp->min > exp->max;
    const int target = reverse ? clamp(known, exp->max, exp->min) : clamp(known, exp->min, exp->max);
    const int value = expression_cc(exp, position);
    const int difference = reverse ? target - value : value - target;
    return difference < -1 ? -1 : difference > 1 ? 1 : 0;
}

static void set_expression_cue(McController *mc, unsigned index, int side) {
    const McExpressionZone cue = side < 0 ? MC_EXP_TOE : side > 0 ? MC_EXP_HEEL : MC_EXP_MIDDLE;
    mc->exp_cue[index] = cue;
    if (mc->view.expression_input == index + 1u && mc->view.expression_cue != cue) {
        mc->view.expression_cue = cue;
        mc->dirty = true;
    }
}

static void reset_expression(McController *mc, unsigned index) {
    mc->last_exp[index] = UINT8_MAX;
    mc->exp_acquired[index] = false;
    set_expression_cue(mc, index, pickup_side(mc, index, mc->expression_position[index]));
}

static void select_scene(McController *mc, unsigned index) {
    const McPage *page = mc->view.page;
    const unsigned mode = page->keys[index].light_mode;
    if (mode < MC_SELECT) return;
    mc->selected[mode - MC_SELECT] = (int8_t)index;
    for (unsigned i = 0; i < MC_KEYS; ++i) {
        if (i != index && page->keys[i].light_mode == mode) {
            McKeyState *other = &mc->keys[i];
            if (other->stable && other->eligible) other->feedback_step = 1;
            else other->step = 0;
            other->displayed_step = 0;
            other->triggered = other->rgb_override = false;
        }
    }
}

static void action(McController *mc, unsigned index, McEvent event) {
    if (!(mc->platform.active_keys & (1u << index))) return;
    const McPage *page = mc->view.page;
    McKeyState *state = &mc->keys[index];
    const McKeyConfig *config = &page->keys[index];
    const McList *list = &config->events[state->step][event];
    if ((event == MC_DOWN || list->first) && !(config->feedback.count && state->feedback_step)) {
        state->triggered = true;
        state->displayed_step = (uint8_t)(state->step + 1u);
        state->rgb_override = false;
        select_scene(mc, index);
    }
    const McList *press = &config->events[state->step][MC_DOWN];
    const McList *release = &config->events[state->step][MC_UP];
    const McEvent tap_event = (press->first || press->name || !(release->first || release->name))
                              ? MC_DOWN : MC_UP;
    if (config->light_mode == MC_TAP && event == tap_event) {
        const uint32_t elapsed = mc->now - state->tap_at;
        if (state->tap_at && elapsed >= 120 && elapsed <= TAP_TIMEOUT_MS) local_tap(mc, elapsed);
        state->tap_at = mc->now ? mc->now : 1;
    }
    if (list->name) {
        snprintf(mc->view.action, sizeof(mc->view.action), "%s", page->payload + list->name);
    }
    if (list->first || list->name) mc->view.midi_feedback[0] = 0;
    queue(mc, list->first);
    if (event == MC_UP || event == MC_LONG_UP) {
        state->step = (uint8_t)((state->step + 1u) % config->steps);
    }
    mc->dirty = true;
}

static bool has_program(const McPage *page, uint16_t active_keys) {
    if (page->kemper_player) return true;
    for (unsigned i = 0; i < MC_KEYS; ++i) {
        if (!(active_keys & (1u << i))) continue;
        const McKeyConfig *key = &page->keys[i];
        for (unsigned step = 0; step < key->steps; ++step) {
            for (unsigned event = 0; event < MC_EVENTS; ++event) {
                uint16_t command = key->events[step][event].first;
                while (command) {
                    if (page->commands[command].opcode == MC_CMD_PC) return true;
                    command = page->commands[command].next;
                }
            }
        }
    }
    return false;
}

static int key_effect(const McPage *page, unsigned index) {
    const McKeyConfig *key = &page->keys[index];
    for (unsigned event = 0; event < MC_EVENTS; ++event) {
        uint16_t id = key->events[0][event].first;
        while (id) {
            const McCommand *command = &page->commands[id];
            if (command->opcode == MC_CMD_CC || command->opcode == MC_CMD_TOGGLE) {
                const int effect = mc_kemper_effect_for_cc(command->number);
                if (effect >= 0) return effect;
            }
            id = command->next;
        }
    }
    return -1;
}

static void set_page(McController *mc, McPage *page) {
    mc->view.page = page;
    for (unsigned i = 0; i < MC_KEYS; ++i) mc->key_effect[i] = (int8_t)key_effect(page, i);
    mc->pc_channels = 0;
    for (unsigned i = 1; i < page->command_count; ++i) {
        const McCommand *command = &page->commands[i];
        if (command->opcode == MC_CMD_PC) mc->pc_channels |= (uint16_t)(1u << (command->channel - 1u));
    }
}

/* Bank and program feedback counts only on channels the page sends Program Change on. */
static bool kemper_channel(const McController *mc, const uint8_t *bytes, unsigned length) {
    const unsigned kind = bytes[0] & 0xf0u;
    if (!mc->pc_channels || !((length == 3 && kind == 0xb0u) || (length == 2 && kind == 0xc0u))) return true;
    return (mc->pc_channels & (1u << (bytes[0] & 0x0fu))) != 0;
}

static bool choose_page(McController *mc, unsigned page) {
    if (page >= MC_PAGES) return false;
    const unsigned slot = mc->page_slot ^ 1u;
    McPage *candidate = &mc->pages[slot];
    candidate->error_line = 0;
    if (!mc->platform.load_page ||
        !mc->platform.load_page(mc->platform.context, page, candidate)) {
        mc->view.page_error_slot = page;
        mc->view.page_error_line = candidate->error_line;
        return false;
    }

    const McPage *previous = mc->view.page;
    if (previous && mc->view.settings.wireless &&
        (previous->wireless_id != candidate->wireless_id || previous->wireless_db != candidate->wireless_db)) {
        mc_controller_midi_reset(mc, MC_RADIO);
    }
    mc->page_slot = (uint8_t)slot;
    set_page(mc, candidate);
    mc->view.page_index = page;
    mc->view.program = candidate->pc_open;
    mc->view.has_program = has_program(candidate, mc->platform.active_keys);
    mc->view.bank = candidate->pc_open / candidate->group_size;
    if (mc->clock.mode == MC_CLOCK_OFF) mc->view.bpm = 0;
    mc->view.action[0] = 0;
    mc->view.remote_name[0] = 0;
    mc->view.host_text[0] = 0;
    memset(mc->host_text, 0, sizeof(mc->host_text));
    mc->view.tuner_active = false;
    mc->view.page_error = false;
    mc->view.picker_open = false;
    mc->view.menu_open = false;
    mc->view.setting_open = false;
    mc->tap_valid = false;
    mc_kemper_init(&mc->kemper, mc->now);
    mc->expressions[0] = candidate->expression[0];
    mc->expressions[1] = candidate->expression[1];
    for (unsigned i = 0; i < 2; ++i) reset_expression(mc, i);
    memset(mc->toggle, 0, sizeof(mc->toggle));
    memset(mc->cc, 0, sizeof(mc->cc));
    memset(mc->selected, -1, sizeof(mc->selected));
    for (unsigned i = 0; i < 16; ++i) mc->program[i] = candidate->pc_open;
    for (unsigned i = 0; i < MC_KEYS; ++i) {
        McKeyState *key = &mc->keys[i];
        key->step = key->displayed_step = key->feedback_step = 0;
        key->tap_at = 0;
        key->eligible = key->held = key->menu_press = key->triggered = key->rgb_override = false;
    }
    mc->dirty = true;
    return true;
}

static void request_page(McController *mc, McValueOp op, unsigned value) {
    const unsigned current = mc->pending_page == MC_NO_PAGE ? mc->view.page_index : mc->pending_page;
    const unsigned page = mc_page_target(current, op, value, mc->platform.has_page,
                                         mc->platform.context);
    if (page != MC_NO_PAGE) {
        mc->pending_page = page == mc->view.page_index ? MC_NO_PAGE : (uint8_t)page;
    }
}

static void picker_preview(McController *mc, unsigned slot) {
    const McPage *page = mc->view.page;
    mc->view.picker_slot = (uint8_t)slot;
    mc->view.picker_valid = true;
    if (slot != mc->view.page_index) {
        McPage *candidate = &mc->pages[mc->page_slot ^ 1u];
        mc->view.picker_valid = mc->platform.load_page &&
            mc->platform.load_page(mc->platform.context, slot, candidate);
        page = candidate;
    }
    snprintf(mc->view.picker_name, sizeof(mc->view.picker_name), "%s",
             mc->view.picker_valid ? page->name : "Invalid page");
    mc->dirty = true;
}

static void disarm_keys(McController *mc) {
    for (unsigned i = 0; i < MC_KEYS; ++i) {
        McKeyState *state = &mc->keys[i];
        if (state->feedback_step) state->step = state->feedback_step - 1u;
        state->feedback_step = 0;
        state->eligible = state->menu_press = false;
    }
}

static void open_menu(McController *mc) {
    if (mc->view.menu_open || mc->view.picker_open || mc->view.calibration_open) return;
    mc->view.menu_open = true;
    mc->view.menu_item = MC_MENU_PAGE_PICKER;
    mc->view.setup_sync_failed = false;
    disarm_keys(mc);
    mc->dirty = true;
}

static void picker_open(McController *mc) {
    if (mc->view.picker_open || mc->view.calibration_open || mc->view.setting_open) return;
    mc->view.picker_open = true;
    disarm_keys(mc);
    picker_preview(mc, mc->view.page_index);
}

static void picker_close(McController *mc) {
    mc->view.picker_open = false;
    disarm_keys(mc);
    mc->dirty = true;
}

void mc_controller_toggle_menu(McController *mc) {
    if (mc->view.calibration_open || mc->view.setup_requested) return;
    if (!mc->view.menu_open && !mc->view.picker_open) {
        open_menu(mc);
    } else {
        mc->view.menu_open = mc->view.setting_open = mc->view.picker_open = false;
        disarm_keys(mc);
        mc->dirty = true;
    }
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
    requeue_loop(mc);
}

static void track_action(McController *mc, McValueOp op, unsigned value) {
    if (mc->view.track_unsaved) {
        snprintf(mc->view.action, sizeof(mc->view.action), "Unsaved Take: open menu");
        mc->dirty = true;
        return;
    }
    if (mc->view.track_state == MC_TRACK_RECORDING && op != MC_RECORD) {
        if (op == MC_RECORD_LOOP && mc->view.track_fixed) return;
        if (mc->view.track_fixed) stop_track(mc);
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
                    stop_track(mc);
                    break;
                }
            }
            break;
        }
        case MC_SET:
            if (value && value <= MC_TRACKS && mc->platform.has_track &&
                mc->platform.has_track(mc->platform.context, value)) {
                mc->view.track = value;
                stop_track(mc);
            }
            break;
        case MC_PLAY:
            stop_track(mc);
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
            stop_track(mc);
            mc->track_size = 0;
            mc->track_started = mc->now;
            mc->view.track_state = MC_TRACK_RECORDING;
            break;
        case MC_RECORD_LOOP: {
            if (mc->view.track_state == MC_TRACK_ARMED) break;
            stop_track(mc);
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
        case MC_STOP: stop_track(mc); break;
        default: break;
    }
    mc->dirty = true;
}

static int moved(McValueOp op, int current, int width, unsigned value) {
    switch (op) {
        case MC_INC: return current + 1;
        case MC_DEC: return current - 1;
        case MC_BANK_INC: return (current / width + 1) * width + current % width;
        case MC_BANK_DEC: return (current / width - 1) * width + current % width;
        case MC_AUTO: return current / width * width + (int)value;
        default: return (int)value;
    }
}

static void control_change(McController *mc, const McCommand *command);

static void bank_messages(McController *mc, unsigned bank) {
    const McPage *page = mc->view.page;
    uint16_t index = page->pc_groups[bank].first;
    while (index) {
        const McCommand *command = &page->commands[index];
        if (command->opcode == MC_CMD_CC || command->opcode == MC_CMD_TOGGLE) control_change(mc, command);
        if (command->opcode == MC_CMD_MIDI) out(mc, page->payload + command->data, command->size);
        index = command->next;
    }
}

static void program(McController *mc, const McCommand *command) {
    const McPage *page = mc->view.page;
    const unsigned channel = command->channel - 1u;
    int maximum = (page->pc_bank_select ? page->pc_bank_select : 1) * 128 - 1;
    if (page->kemper_player) maximum = 623;
    const int previous = mc->program[channel];
    const unsigned value = (unsigned)clamp(moved(command->op, previous, page->group_size,
                                                command->value), 0, maximum);
    const unsigned bank = value / 128u;
    mc->program[channel] = (uint16_t)value;
    mc->view.program = value;
    mc->view.bank = value / page->group_size;
    if (bank != (unsigned)previous / 128u) {
        if (bank < 10 && page->pc_groups[bank].first) bank_messages(mc, bank);
        else if (page->kemper_player) cc_out(mc, command->channel, 32, bank);
    }
    const uint8_t bytes[] = {(uint8_t)(0xc0u | channel), (uint8_t)(value & 127u)};
    out(mc, bytes, sizeof(bytes));
    mc->dirty = true;
}

static void control_change(McController *mc, const McCommand *command) {
    const unsigned channel = command->channel - 1u, number = command->number;
    int value = command->value;
    if (command->opcode == MC_CMD_TOGGLE) {
        const int effect = mc->view.page->kemper_player ? mc_kemper_effect_for_cc(number) : -1;
        if (effect >= 0 && (mc->kemper.effect_known & (1u << effect))) {
            const uint8_t mask = (uint8_t)(1u << effect);
            mc->kemper.effect_enabled ^= mask;
            value = mc->kemper.effect_enabled & mask ? 127 : 0;
            mc->dirty = true;
            mc->cc[channel][number] = (uint8_t)value;
            cc_out(mc, command->channel, number, (unsigned)value);
            return;
        }
        uint8_t *toggles = &mc->toggle[channel][number / 8];
        const unsigned bit = 1u << (number % 8);
        if (*toggles & bit) value = value ? 0 : 127;
        *toggles ^= (uint8_t)bit;
    } else if (command->op == MC_AUTO_TAP) {
        const McPage *page = mc->view.page;
        const uint32_t elapsed = mc->now - mc->tap_at;
        const bool valid = mc->tap_valid;
        mc->tap_at = mc->now;
        mc->tap_valid = true;
        if (!valid || elapsed < 120 || elapsed > TAP_TIMEOUT_MS) return;
        local_tap(mc, elapsed);
        const int low = page->tap_min, high = page->tap_max;
        if (high <= low) return;
        const int range = high - low;
        value = ((clamp((int)(60000u / elapsed), low, high) - low) * 127 + range / 2) / range;
    } else {
        const unsigned width = mc->view.page->cc_group[number];
        value = moved(command->op, mc->cc[channel][number], width ? (int)width : 1, command->value);
    }
    value = clamp(value, 0, 127);
    mc->cc[channel][number] = (uint8_t)value;
    cc_out(mc, command->channel, number, (unsigned)value);
}

static void system_common(McController *mc, const McCommand *command) {
    const bool spp = command->opcode == MC_CMD_SONG_POSITION;
    const uint16_t previous = spp ? mc->song_position : mc->song;
    if (command->op == MC_RESET) {
        if (spp) mc->song_position = 0;
        else mc->song = 0;
        return;
    }
    const unsigned value = (unsigned)clamp(moved(command->op, previous, 1, command->value),
                                           0, spp ? 16383 : 127);
    if (spp) mc->song_position = (uint16_t)value;
    else mc->song = (uint8_t)value;
    const uint8_t bytes[] = {spp ? 0xf2 : 0xf3, (uint8_t)(value & 127u), (uint8_t)(value >> 7)};
    out(mc, bytes, spp ? 3 : 2);
}

static bool command_run(McController *mc, const McCommand *command) {
    const uint8_t *data = mc->view.page->payload + command->data;
    switch (command->opcode) {
        case MC_CMD_MIDI: out(mc, data, command->size); break;
        case MC_CMD_PC: program(mc, command); break;
        case MC_CMD_CC:
        case MC_CMD_TOGGLE: control_change(mc, command); break;
        case MC_CMD_PAGE: request_page(mc, command->op, command->value); break;
        case MC_CMD_PAGE_PICKER: picker_open(mc); break;
        case MC_CMD_MENU: open_menu(mc); break;
        case MC_CMD_PANIC:
            mc->view.track_loop = false;
            memset(mc->loop_notes, 0, sizeof(mc->loop_notes));
            mc->loop_sustain = 0;
            stop_track(mc);
            disarm_keys(mc);
            mc->read_job = mc->write_job;
            mc->pending_page = MC_NO_PAGE;
            if (mc->platform.midi_panic) mc->platform.midi_panic(mc->platform.context);
            for (unsigned i = 0; i < MC_PANIC_MESSAGES; ++i) {
                uint8_t bytes[3];
                mc_midi_panic_message(i, bytes);
                if (mc->platform.midi_panic) mc->known_cc[bytes[0] & 15u][bytes[1]] = 0;
                else out(mc, bytes, sizeof(bytes));
            }
            mc->view.midi_feedback[0] = 0;
            snprintf(mc->view.action, sizeof(mc->view.action), "MIDI panic");
            return false;
        case MC_CMD_TRACK: track_action(mc, command->op, command->value); break;
        case MC_CMD_HID:
            if (mc->platform.hid &&
                !mc->platform.hid(mc->platform.context, command->op, data, command->size)) return false;
            break;
        case MC_CMD_WAIT:
            mc->resume_at = mc->now + command->value;
            mc->delay_pending = true;
            break;
        case MC_CMD_SONG_POSITION:
        case MC_CMD_SONG_SELECT: system_common(mc, command); break;
        case MC_CMD_EXP: {
            McExpression *exp = &mc->expressions[command->number];
            exp->channel = data[0];
            exp->cc = data[1];
            exp->min = data[2];
            exp->max = data[3];
            reset_expression(mc, command->number);
            break;
        }
    }
    return true;
}

static void jobs(McController *mc) {
    if (mc->delay_pending && !reached(mc->now, mc->resume_at)) return;
    mc->delay_pending = false;
    unsigned budget = 32;
    while (mc->read_job != mc->write_job && budget-- && !mc->delay_pending) {
        uint16_t *job = &mc->jobs[mc->read_job];
        const McCommand *command = &mc->view.page->commands[*job];
        mc->command_midi = true;
        const bool done = command_run(mc, command);
        mc->command_midi = false;
        if (!done) break;
        *job = command->next;
        if (!*job) mc->read_job = (uint8_t)((mc->read_job + 1u) % MC_QUEUE);
    }
    if (mc->read_job == mc->write_job && !mc->delay_pending && mc->pending_page != MC_NO_PAGE) {
        const unsigned target = mc->pending_page;
        mc->pending_page = MC_NO_PAGE;
        if (choose_page(mc, target)) {
            if (mc->platform.remember_page) mc->platform.remember_page(mc->platform.context, target);
            uint8_t bytes[3];
            if (page_load_message(mc, bytes)) {
                const McPort port = mc_view_midi_port(&mc->view);
                mc->platform.midi(mc->platform.context, MC_USB, bytes, sizeof(bytes));
                mc->platform.midi(mc->platform.context, port, bytes, sizeof(bytes));
                show_midi(mc, bytes, sizeof(bytes));
            }
        } else {
            mc->view.page_error = true;
            mc->dirty = true;
        }
    }
}

static bool menu_control(McController *mc, int delta, bool click);

static void menu_back(McController *mc) {
    if (mc->view.picker_open) picker_close(mc);
    else if (mc->view.setting_open) mc->view.setting_open = false;
    else mc->view.menu_open = false;
    disarm_keys(mc);
    mc->dirty = true;
}

static void menu_switch(McController *mc, uint16_t key) {
    const McMenuControls controls = mc->view.menu_controls;
    if (controls == MC_MENU_ENCODER_ONLY) return;
    const uint16_t back = controls == MC_MENU_ENCODER ? mc->platform.back_key :
                          controls == MC_MENU_FOUR_SWITCH ? MC_KEY_B : MC_KEY_2;
    if (key == back) {
        menu_back(mc);
    } else if (controls == MC_MENU_FOUR_SWITCH) {
        if (key == MC_KEY_1) menu_control(mc, -1, false);
        if (key == MC_KEY_2) menu_control(mc, 1, false);
        if (key == MC_KEY_A) menu_control(mc, 0, true);
    }
}

static void menu_tap_hold(McController *mc, uint32_t duration) {
    enum { SELECT_MS = 700, BACK_MS = 2000 };
    if (duration >= BACK_MS) menu_back(mc);
    else if (duration >= SELECT_MS) menu_control(mc, 0, true);
    else menu_control(mc, 1, false);
}

static void scan(McController *mc, uint16_t keys) {
    for (unsigned i = 0; i < MC_KEYS; ++i) {
        McKeyState *state = &mc->keys[i];
        const bool down = (keys & (1u << i)) != 0;
        if (state->raw != down) {
            state->raw = down;
            state->raw_since = mc->now;
        }
        if (state->stable != state->raw && mc->now - state->raw_since >= DEBOUNCE_MS) {
            state->stable = state->raw;
            mc->view.held_keys ^= (uint16_t)(1u << i);
            mc->dirty = true;
            if (state->stable) {
                state->down_since = mc->now;
                state->held = false;
                state->eligible = !mc->view.picker_open && !mc->view.menu_open;
                state->menu_press = !state->eligible && mc->view.menu_controls == MC_MENU_TAP_HOLD && i == 0;
                if (state->eligible) action(mc, i, MC_DOWN);
                else if (!state->menu_press) menu_switch(mc, (uint16_t)(1u << i));
            } else if (state->menu_press) {
                state->menu_press = false;
                menu_tap_hold(mc, mc->now - state->down_since);
            } else if (state->eligible) {
                action(mc, i, state->held ? MC_LONG_UP : MC_UP);
                if (state->feedback_step) state->step = state->feedback_step - 1u;
                state->feedback_step = 0;
                state->eligible = false;
            }
        }
        if (state->stable && state->eligible && !state->held &&
            mc->now - state->down_since >= mc->view.page->long_ms) {
            state->held = true;
            action(mc, i, MC_HOLD);
        }
    }
}

static uint32_t scaled(uint32_t rgb, unsigned percent) {
    const uint32_t red = ((rgb >> 16) & 255u) * percent / 100u;
    const uint32_t green = ((rgb >> 8) & 255u) * percent / 100u;
    const uint32_t blue = (rgb & 255u) * percent / 100u;
    return red << 16 | green << 8 | blue;
}

static void show_kemper(McController *mc) {
    static const char *const notes[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const McKemper *k = &mc->kemper;
    mc->view.tuner_active = k->tuner;
    mc->view.cents = k->cents;
    snprintf(mc->view.tuner, sizeof(mc->view.tuner), "%s", k->note < 12 ? notes[k->note] : "-");
    snprintf(mc->view.remote_name, sizeof(mc->view.remote_name), "%s", k->name);
    if (k->rig_known) {
        mc->view.program = k->rig;
        mc->view.bank = k->rig / mc->view.page->group_size;
    }
    mc->dirty = true;
}

static void display(McController *mc) {
    const McPage *page = mc->view.page;
    bool changed = mc->dirty;
    for (unsigned i = 0; i < MC_KEYS; ++i) {
        const McKeyConfig *key = &page->keys[i];
        const McKeyState *state = &mc->keys[i];
        unsigned step = state->triggered ? state->displayed_step : 0;
        unsigned light = page->led_brightness;
        if (key->light_mode >= MC_SELECT &&
            mc->selected[key->light_mode - MC_SELECT] != (int)i) {
            if (page->dim_selection && page->low_light) {
                light /= page->low_light;
                step = 1;
            } else light = 0;
        }
        if (key->light_mode == MC_TAP && mc->view.bpm) {
            bool lit = true;
            if (mc->clock.mode != MC_CLOCK_OFF) {
                lit = mc_clock_beat_lit(&mc->clock);
            } else if (state->tap_at) {
                const uint32_t beat_ms = mc->clock.local_beat_us / 1000u;
                if (beat_ms) {
                    const uint32_t phase_us = ((mc->now - state->tap_at) % beat_ms) * 1000u;
                    lit = phase_us < mc_tempo_pulse_us(mc->clock.local_beat_us);
                }
            }
            if (!lit) light = mc->view.settings.tap_led == MC_TAP_LED_OFF ? 0 : light / 8u;
        }
        if (mc->view.page->kemper_player && mc->kemper.effect_known) {
            const int effect = mc->key_effect[i];
            if (effect >= 0 && (mc->kemper.effect_known & (1u << effect))) {
                if (mc->kemper.effect_enabled & (1u << effect)) step = 1;
                else light /= 10;
            }
        }
        if (!(key->color_set & (1u << step))) step = 0;
        for (unsigned led = 0; led < 3; ++led) {
            const uint32_t color = state->rgb_override ? scaled(state->override[led], page->led_brightness)
                                                      : scaled(key->colors[step][led], light);
            changed |= mc->view.leds[i][led] != color;
            mc->view.leds[i][led] = color;
        }
    }
    if (changed && mc->platform.show) mc->platform.show(mc->platform.context, &mc->view);
    mc->dirty = false;
}

static void sync_keys(McController *mc, uint16_t held) {
    held &= mc->platform.active_keys;
    mc->view.held_keys = held;
    for (unsigned i = 0; i < MC_KEYS; ++i) {
        mc->keys[i].raw = mc->keys[i].stable = (held & (1u << i)) != 0;
        mc->keys[i].eligible = mc->keys[i].held = mc->keys[i].menu_press = false;
    }
}

void mc_controller_close_calibration(McController *mc, uint16_t keys, bool encoder_pressed) {
    sync_keys(mc, keys);
    mc->encoder_pressed = encoder_pressed;
    mc->view.calibration_open = false;
    mc->dirty = true;
}

void mc_controller_init(McController *mc, McPlatform platform, unsigned page,
                        uint16_t held, uint32_t now) {
    memset(mc, 0, sizeof(*mc));
    mc->platform = platform;
    if (!mc->platform.active_keys) mc->platform.active_keys = MC_ALL_KEYS;
    if (!mc->platform.back_key) mc->platform.back_key = MC_KEY_E;
    mc->view.radio_available = platform.radio_available;
    mc->view.menu_controls = platform.menu_controls;
    mc->view.no_expression = platform.no_expression;
    mc->view.jack_inputs = platform.jack_inputs;
    mc->view.track = 1;
    mc->pending_page = MC_NO_PAGE;
    mc->now = now;
    mc->encoder_value = 64;
    memset(mc->expression_position, 255, sizeof(mc->expression_position));
    memset(mc->known_cc, 255, sizeof(mc->known_cc));
    memset(mc->selected, -1, sizeof(mc->selected));
    const bool requested_page_loaded = choose_page(mc, page);
    if (!requested_page_loaded && page != 0) choose_page(mc, 0);
    for (unsigned i = 1; !mc->view.page && platform.has_page && i < MC_PAGES; ++i) {
        if (i != page && platform.has_page(platform.context, i)) choose_page(mc, i);
    }
    if (!mc->view.page) {
        mc_page_demo(&mc->pages[0], 0, mc->platform.active_keys, platform.menu_controls);
        set_page(mc, &mc->pages[0]);
        mc->view.has_program = has_program(mc->view.page, mc->platform.active_keys);
        mc->expressions[0] = mc->view.page->expression[0];
        mc->expressions[1] = mc->view.page->expression[1];
        memset(mc->last_exp, 255, sizeof(mc->last_exp));
    }
    mc->view.page_error = !requested_page_loaded;
    sync_keys(mc, held);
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
    out(mc, row->bytes, row->size);
}

static void play_track(McController *mc) {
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
            if (!loop) stop_track(mc);
            break;
        }
        const McTrackRow *row = &mc->track_rows[mc->track_cursor];
        if (elapsed < row->at) break;
        ++mc->track_cursor;
        if (!row->size) continue;
        if (loop) play_loop_midi(mc, row);
        else if (row->bytes[0] >= 0x80) out(mc, row->bytes, row->size);
        else if (row->size == 3 && row->bytes[0] < MC_KEYS &&
                 row->bytes[1] < MC_EVENTS && row->bytes[2] < MC_STEPS) {
            const unsigned index = row->bytes[0];
            mc->keys[index].step = (uint8_t)(row->bytes[2] % mc->view.page->keys[index].steps);
            action(mc, index, row->bytes[1]);
        }
    }
}

void mc_controller_poll(McController *mc, uint16_t keys, uint32_t now) {
    mc->now = now;
    if (mc->view.midi_feedback[0] && now - mc->midi_feedback_at >= MIDI_FEEDBACK_MS) {
        mc->view.midi_feedback[0] = 0;
        mc->dirty = true;
    }
    if (!mc->view.calibration_open) scan(mc, keys & mc->platform.active_keys);
    play_track(mc);
    jobs(mc);
    if (mc->view.page->kemper_player && mc->platform.midi) {
        uint8_t message[13];
        const bool connected = mc->kemper.connected;
        const unsigned length = mc_kemper_tick(&mc->kemper, now, message);
        if (length) {
            const McPort port = mc_view_midi_port(&mc->view);
            mc->platform.midi(mc->platform.context, port, message, length);
            mc->platform.midi(mc->platform.context, MC_USB, message, length);
        }
        if (connected && !mc->kemper.connected) show_kemper(mc);
    }
    display(mc);
}

typedef struct { McController *mc; McPort port; } Receive;

static bool remote_cc(McController *mc, unsigned cc, unsigned value) {
    if (cc >= 1 && cc <= MC_KEYS && value >= 1 && value <= 4) {
        static const McEvent event[] = {MC_DOWN, MC_HOLD, MC_UP, MC_LONG_UP};
        action(mc, cc - 1u, event[value - 1u]);
    } else if (cc >= 16 && cc <= 18 && value == 127) {
        static const McValueOp op[] = {MC_PLAY, MC_STOP, MC_RECORD};
        track_action(mc, op[cc - 16u], 0);
    } else if (cc == 19 && value) {
        track_action(mc, MC_SET, value);
    } else if (cc == 20 && value < MC_PAGES) {
        request_page(mc, MC_SET, value);
    } else if (cc >= 21 && cc <= 30 && value >= 1 && value <= MC_STEPS) {
        const unsigned key = cc - 21u;
        if ((mc->platform.active_keys & (1u << key)) && value <= mc->view.page->keys[key].steps) {
            McKeyState *state = &mc->keys[key];
            state->step = (uint8_t)(value - 1u);
            state->displayed_step = (uint8_t)(value - 1u);
            state->triggered = true;
            state->rgb_override = false;
            mc->dirty = true;
        }
    } else return false;
    return true;
}

static bool remote_rgb(McController *mc, const uint8_t *bytes, unsigned length) {
    if (length != 15 || memcmp(bytes, (const uint8_t[]){0xf0, 0x00, 0x04, 0x10}, 4) ||
        bytes[4] < 1 || bytes[4] > MC_KEYS || bytes[14] != 0xf7) return false;
    if (!(mc->platform.active_keys & (1u << (bytes[4] - 1u)))) return true;
    McKeyState *key = &mc->keys[bytes[4] - 1u];
    for (unsigned i = 0; i < 3; ++i) {
        const uint8_t *rgb = bytes + 5 + 3 * i;
        key->override[i] = (uint32_t)rgb[0] << 17 | (uint32_t)rgb[1] << 9 | (uint32_t)rgb[2] << 1;
    }
    key->rgb_override = true;
    mc->dirty = true;
    return true;
}

static bool receive_host_text(McController *mc, McPort port, unsigned cc, unsigned value) {
    enum { SELECT_HIGH = 99, SELECT_LOW = 98, DATA = 6, BEGIN = 2, COMMIT = 1 };
    McHostText *host = &mc->host_text[port];
    if (cc == SELECT_HIGH || cc == 100 || cc == 101) {
        host->high = cc == SELECT_HIGH && value == 79;
        host->selected = host->open = false;
    } else if (cc == SELECT_LOW) {
        host->selected = host->high && value == 67;
        host->open = false;
    } else if (cc == DATA && host->selected) {
        if (value == BEGIN) {
            host->used = 0;
            host->open = true;
        } else if (host->open && value == COMMIT) {
            host->text[host->used] = 0;
            snprintf(mc->view.host_text, sizeof(mc->view.host_text), "%s", host->text);
            host->open = false;
            mc->dirty = true;
        } else if (host->open) {
            if (value >= 32 && value <= 126 && host->used < sizeof(host->text) - 1u)
                host->text[host->used++] = (char)value;
            else host->open = false;
        }
        return true;
    }
    return false;
}

static bool receive_key_feedback(McController *mc, const uint8_t *bytes, unsigned length) {
    const unsigned kind = bytes[0] & 0xf0u;
    if (!((kind == 0xb0u && length == 3) || (kind == 0xc0u && length == 2))) return false;
    bool matched_cc = false;
    for (unsigned i = 0; i < MC_KEYS; ++i) {
        if (!(mc->platform.active_keys & (1u << i))) continue;
        const McKeyConfig *key = &mc->view.page->keys[i];
        const McKeyFeedback *feedback = &key->feedback;
        if (feedback->status != bytes[0]) continue;
        unsigned displayed = 0;
        unsigned next = 0; /* One-based, zero leaves the next step alone. */
        if (feedback->count) {
            if (kind == 0xb0u && bytes[1] != feedback->number) continue;
            const uint8_t value = kind == 0xb0u ? bytes[2] : bytes[1];
            for (unsigned step = 0; step < feedback->count; ++step) {
                if (feedback->values[step] == value) {
                    displayed = step + 1u;
                    break;
                }
            }
            if (!displayed) continue;
            next = displayed % key->steps + 1u;
        } else {
            const bool matches_number = bytes[1] == feedback->number;
            if (kind == 0xb0u) {
                if (!matches_number || (bytes[2] != feedback->on && bytes[2] != feedback->off)) continue;
                displayed = bytes[2] == feedback->on;
            } else displayed = matches_number;
            if (key->steps == 2) next = displayed + 1u;
        }
        if (kind == 0xb0u) matched_cc = true;
        McKeyState *state = &mc->keys[i];
        if (next) {
            if (state->stable && state->eligible) state->feedback_step = (uint8_t)next;
            else state->step = (uint8_t)(next - 1u);
        }
        state->triggered = displayed != 0;
        state->displayed_step = (uint8_t)displayed;
        state->rgb_override = false;
        if (displayed) select_scene(mc, i);
        else if (key->light_mode >= MC_SELECT &&
                 mc->selected[key->light_mode - MC_SELECT] == (int)i)
            mc->selected[key->light_mode - MC_SELECT] = -1;
        mc->dirty = true;
    }
    return matched_cc;
}

static void received(void *context, const uint8_t *bytes, unsigned length) {
    const Receive *rx = context;
    McController *mc = rx->mc;
    const McPage *page = mc->view.page;
    static const uint8_t diagnostics[] = {0xf0, 0x7d, 'O', 'C', 1, 0xf7};
    if (rx->port == MC_USB && mc->platform.midi_diagnostics && mc->platform.midi &&
        length == sizeof(diagnostics) && !memcmp(bytes, diagnostics, sizeof(diagnostics))) {
        uint32_t counters[MC_MIDI_DIAGNOSTIC_COUNT];
        mc->platform.midi_diagnostics(mc->platform.context, counters);
        uint8_t reply[6 + 5 * MC_MIDI_DIAGNOSTIC_COUNT] = {0xf0, 0x7d, 'O', 'C', 2};
        for (unsigned i = 0; i < MC_MIDI_DIAGNOSTIC_COUNT; ++i)
            for (unsigned digit = 0; digit < 5; ++digit)
                reply[5 + i * 5 + digit] = (counters[i] >> (7u * digit)) & 0x7fu;
        reply[sizeof(reply) - 1] = 0xf7;
        mc->platform.midi(mc->platform.context, MC_USB, reply, sizeof(reply));
        return;
    }
    if (length == 1 && mc->clock.mode != MC_CLOCK_OFF) {
        const McPort input = clock_input(mc);
        if (rx->port == input) {
            mc_clock_receive(&mc->clock, bytes[0]);
            if (bytes[0] == 0xfa || bytes[0] == 0xfc) requeue_loop(mc);
            if (bytes[0] == 0xf8) capture_clock_pulse(mc);
        }
        else if (bytes[0] == 0xf8) return;
    }
    if (length == 3 && page->display_text_ch && mc->view.menu_controls != MC_MENU_TAP_HOLD &&
        bytes[0] == (0xb0u | (page->display_text_ch - 1u)) &&
        receive_host_text(mc, rx->port, bytes[1], bytes[2])) return;
    const bool feedback_cc = receive_key_feedback(mc, bytes, length);
    if (page->external && !feedback_cc &&
        ((length == 3 && bytes[0] == (0xb0u | (page->external_ch - 1u)) &&
          remote_cc(mc, bytes[1], bytes[2])) || remote_rgb(mc, bytes, length))) return;
    if (length == 3 && (bytes[0] & 0xf0u) == 0xb0) {
        const unsigned channel = bytes[0] & 0x0fu;
        uint8_t *known = &mc->known_cc[channel][bytes[1]];
        if (*known != bytes[2]) {
            *known = bytes[2];
            for (unsigned i = 0; i < 2; ++i) {
                const McExpression *exp = &mc->expressions[i];
                if (exp->pickup && exp->channel == channel + 1u && exp->cc == bytes[1]) reset_expression(mc, i);
            }
        }
    }
    if (mc->view.page->kemper_player && kemper_channel(mc, bytes, length) &&
        mc_kemper_receive(&mc->kemper, bytes, length, mc->now)) {
        show_kemper(mc);
        /* Bank and program changes may be for other gear, so they still pass through. */
        if (bytes[0] == 0xf0) return;
    }
    if (page->through && mc->platform.midi) {
        const McPort target = rx->port == MC_USB ? mc_view_midi_port(&mc->view) : MC_USB;
        mc->platform.midi(mc->platform.context, target, bytes, length);
    }
}

void mc_controller_midi(McController *mc, McPort port, uint8_t byte) {
    if (port != MC_USB && port != mc_view_midi_port(&mc->view)) return;
    Receive receive = {mc, port};
    mc_midi_byte(&mc->midi_rx[port], byte, received, &receive);
}

void mc_controller_midi_reset(McController *mc, McPort port) {
    if ((unsigned)port < MC_PORTS) {
        mc->midi_rx[port] = (McMidiParser){0};
        mc->host_text[port] = (McHostText){0};
    }
    if (port == clock_input(mc)) {
        mc_clock_input_lost(&mc->clock);
        requeue_loop(mc);
    }
}

void mc_controller_expression_lost(McController *mc, unsigned index) {
    if (index >= 2) return;
    mc->expression_position[index] = UINT8_MAX;
    reset_expression(mc, index);
    if (mc->view.expression_input != index + 1u) return;
    const unsigned other = index ^ 1u;
    const unsigned position = mc->expression_position[other];
    mc->view.expression_input = position <= 127u ? (uint8_t)(other + 1u) : 0;
    mc->view.expression_value = position <= 127u ? (uint8_t)((position * 100u + 63u) / 127u) : 0;
    mc->view.expression_cue = position <= 127u ? mc->exp_cue[other] : MC_EXP_MIDDLE;
    if (mc->view.page->display_expression) mc->dirty = true;
}

void mc_controller_expression(McController *mc, unsigned index, unsigned value) {
    if (index >= 2 || value > 127 || mc->view.calibration_open) return;
    const unsigned previous = mc->expression_position[index];
    if (previous != value) {
        mc->expression_position[index] = (uint8_t)value;
        mc->view.expression_input = (uint8_t)(index + 1u);
        mc->view.expression_value = (uint8_t)((value * 100u + 63u) / 127u);
        mc->view.expression_cue = mc->exp_cue[index];
        if (mc->view.page->display_expression) mc->dirty = true;
    }
    const McExpression *expression = &mc->expressions[index];
    const McExpressionZone old_zone = previous > 127 ? MC_EXP_MIDDLE : mc->exp_zone[index];
    const McExpressionZone zone = value <= (old_zone == MC_EXP_HEEL ? 5u : 2u) ? MC_EXP_HEEL :
                                  value >= (old_zone == MC_EXP_TOE ? 122u : 125u) ? MC_EXP_TOE : MC_EXP_MIDDLE;
    mc->exp_zone[index] = zone;
    if (previous <= 127 && zone != old_zone) {
        if (zone == MC_EXP_HEEL) queue(mc, expression->heel.first);
        else if (zone == MC_EXP_TOE) queue(mc, expression->toe.first);
    }
    if (!expression->channel) return;
    if (expression->pickup && !mc->exp_acquired[index]) {
        const int side = pickup_side(mc, index, value);
        const int before = pickup_side(mc, index, previous);
        if (side && (previous > 127 || before == side)) {
            set_expression_cue(mc, index, side);
            return;
        }
        mc->exp_acquired[index] = true;
        set_expression_cue(mc, index, 0);
    }
    const int scaled_value = expression_cc(expression, value);
    if (mc->last_exp[index] != (uint8_t)scaled_value) {
        mc->last_exp[index] = (uint8_t)scaled_value;
        cc_out(mc, expression->channel, expression->cc, (unsigned)scaled_value);
    }
}

unsigned mc_view_menu_count(const McView *view) {
    return MC_MENU_COUNT - !view->radio_available - view->no_expression - !view->track_unsaved -
           (view->jack_inputs ? 0u : MC_JACKS);
}

bool mc_view_menu_has_item(const McView *view, McMenuItem item) {
    if (item == MC_MENU_EXP_CALIBRATION) return !view->no_expression;
    if (item == MC_MENU_WIRELESS) return view->radio_available;
    if (item == MC_MENU_TRACK_TAKE) return view->track_unsaved;
    if (item == MC_MENU_JACK_1 || item == MC_MENU_JACK_2) return view->jack_inputs;
    return item < MC_MENU_COUNT;
}

unsigned mc_view_menu_position(const McView *view) {
    unsigned position = 0;
    for (unsigned i = 0; i < (unsigned)view->menu_item && i < MC_MENU_COUNT; ++i)
        position += mc_view_menu_has_item(view, (McMenuItem)i);
    return position;
}

/* Centres the selection so the window scrolls the same way in both directions. */
unsigned mc_view_menu_first_row(const McView *view, unsigned rows) {
    const unsigned count = mc_view_menu_count(view);
    if (count <= rows) return 0;
    const unsigned position = mc_view_menu_position(view);
    const unsigned first = position > rows / 2u ? position - rows / 2u : 0;
    return first < count - rows ? first : count - rows;
}

McPort mc_view_midi_port(const McView *view) {
    return view->settings.wireless ? MC_RADIO : MC_DIN;
}

McSetting mc_menu_setting(McMenuItem item) {
    switch (item) {
        case MC_MENU_MIDI_CLOCK: return MC_SETTING_CLOCK;
        case MC_MENU_TAP_LED: return MC_SETTING_TAP_LED;
        case MC_MENU_TRACK_START: return MC_SETTING_TRACK_START;
        case MC_MENU_WIRELESS: return MC_SETTING_WIRELESS;
        case MC_MENU_JACK_1: return MC_SETTING_JACK_1;
        case MC_MENU_JACK_2: return MC_SETTING_JACK_2;
        default: return MC_SETTING_COUNT;
    }
}

unsigned mc_setting_value(McSettings settings, McSetting setting) {
    switch (setting) {
        case MC_SETTING_CLOCK: return (unsigned)settings.clock_mode;
        case MC_SETTING_TAP_LED: return (unsigned)settings.tap_led;
        case MC_SETTING_TRACK_START: return (unsigned)settings.track_start;
        case MC_SETTING_WIRELESS: return settings.wireless;
        case MC_SETTING_JACK_1: return (unsigned)settings.jacks[0];
        case MC_SETTING_JACK_2: return (unsigned)settings.jacks[1];
        default: return 0;
    }
}

static void edit_setting(McController *mc, McSetting setting, int delta, bool click) {
    static const unsigned counts[] = { [MC_SETTING_CLOCK] = MC_CLOCK_MODE_COUNT,
        [MC_SETTING_TAP_LED] = MC_TAP_LED_MODE_COUNT, [MC_SETTING_TRACK_START] = MC_TRACK_START_MODE_COUNT,
        [MC_SETTING_WIRELESS] = 2, [MC_SETTING_JACK_1] = MC_JACK_MODE_COUNT,
        [MC_SETTING_JACK_2] = MC_JACK_MODE_COUNT };
    if ((unsigned)setting >= MC_SETTING_COUNT) return;
    const unsigned count = counts[setting];
    if (delta) {
        const unsigned step = delta > 0 ? 1u : count - 1u;
        mc->view.setting_choice = (mc->view.setting_choice + step) % count;
        mc->view.setting_save_failed = false;
        mc->dirty = true;
    }
    if (!click) return;

    const unsigned choice = mc->view.setting_choice;
    McSettings next = mc->view.settings;
    if (choice != mc_setting_value(next, setting)) {
        if (!mc->view.setup_missing && mc->platform.save_setting &&
            !mc->platform.save_setting(mc->platform.context, setting, choice)) {
            mc->view.setting_save_failed = mc->dirty = true;
            return;
        }
        switch (setting) {
            case MC_SETTING_CLOCK: next.clock_mode = (McClockMode)choice; break;
            case MC_SETTING_TAP_LED: next.tap_led = (McTapLedMode)choice; break;
            case MC_SETTING_TRACK_START: next.track_start = (McTrackStart)choice; break;
            case MC_SETTING_WIRELESS: next.wireless = choice != 0; break;
            case MC_SETTING_JACK_1: next.jacks[0] = (McJackMode)choice; break;
            case MC_SETTING_JACK_2: next.jacks[1] = (McJackMode)choice; break;
            default: return;
        }
        mc_controller_set_settings(mc, next);
    }
    mc->view.setting_open = mc->view.menu_open = false;
    mc->dirty = true;
}

static bool menu_control(McController *mc, int delta, bool click) {
    if (mc->view.setting_open) {
        if (mc->view.menu_item == MC_MENU_TRACK_TAKE) {
            if (delta) {
                mc->view.setting_choice ^= 1u;
                mc->view.setting_save_failed = false;
                mc->dirty = true;
            }
            if (click) {
                const bool discard = mc->view.setting_choice != 0;
                if (discard || write_take(mc)) {
                    mc->view.track_unsaved = false;
                    mc->view.setting_open = mc->view.menu_open = false;
                    snprintf(mc->view.action, sizeof(mc->view.action), "%s",
                             discard ? "Take discarded" : "Track saved");
                } else mc->view.setting_save_failed = true;
                mc->dirty = true;
            }
        } else edit_setting(mc, mc_menu_setting(mc->view.menu_item), delta, click);
        return true;
    }
    if (mc->view.picker_open) {
        if (delta) {
            const McValueOp direction = delta > 0 ? MC_INC : MC_DEC;
            const unsigned slot = mc_page_target(mc->view.picker_slot, direction, 0,
                                                 mc->platform.has_page, mc->platform.context);
            if (slot != MC_NO_PAGE) picker_preview(mc, slot);
        }
        if (click && mc->view.picker_valid) {
            mc->view.menu_open = false;
            picker_close(mc);
            if (mc->view.picker_slot != mc->view.page_index)
                request_page(mc, MC_SET, mc->view.picker_slot);
        }
        return true;
    }
    if (mc->view.menu_open) {
        if (delta) {
            const unsigned step = delta > 0 ? 1u : MC_MENU_COUNT - 1u;
            do {
                mc->view.menu_item = (McMenuItem)((mc->view.menu_item + step) % MC_MENU_COUNT);
            } while (!mc_view_menu_has_item(&mc->view, mc->view.menu_item));
            mc->view.setup_sync_failed = false;
            mc->dirty = true;
        }
        if (!click) return true;
        const McSetting setting = mc_menu_setting(mc->view.menu_item);
        if (mc->view.menu_item == MC_MENU_PAGE_PICKER) {
            picker_open(mc);
        } else if (mc->view.menu_item == MC_MENU_EXP_CALIBRATION) {
            mc->view.menu_open = false;
            mc->view.calibration_open = true;
            mc->dirty = true;
        } else if (mc->view.menu_item == MC_MENU_USB_SETUP &&
                   !mc->view.setup_missing && mc->view.track_state == MC_TRACK_IDLE &&
                   !mc->view.track_unsaved) {
            mc->view.setup_requested = true;
        } else if (mc->view.menu_item == MC_MENU_TRACK_TAKE) {
            mc->view.setting_open = mc->dirty = true;
            mc->view.setting_choice = 0;
            mc->view.setting_save_failed = false;
        } else if (setting != MC_SETTING_COUNT) {
            mc->view.setting_open = true;
            mc->view.setting_choice = mc_setting_value(mc->view.settings, setting);
            mc->view.setting_save_failed = false;
            mc->dirty = true;
        }
        return true;
    }
    return false;
}

/* Without a back switch, a press in a menu selects on release and goes back once held. */
static bool encoder_only_click(McController *mc, bool pressed) {
    enum { BACK_MS = 700 };
    const bool in_menu = mc->view.menu_open || mc->view.picker_open;
    if (pressed && !mc->encoder_pressed) {
        mc->encoder_down_at = mc->now;
        mc->encoder_consumed = !in_menu;
        return !in_menu;
    }
    if (mc->encoder_consumed) return false;
    if (pressed) {
        if (in_menu && mc->now - mc->encoder_down_at >= BACK_MS) {
            mc->encoder_consumed = true;
            menu_back(mc);
        }
        return false;
    }
    if (!mc->encoder_pressed) return false;
    mc->encoder_consumed = true;
    return in_menu;
}

void mc_controller_encoder(McController *mc, int delta, bool pressed) {
    const bool click = mc->view.menu_controls == MC_MENU_ENCODER_ONLY ? encoder_only_click(mc, pressed) :
                       pressed && !mc->encoder_pressed;
    mc->encoder_pressed = pressed;
    if (mc->view.calibration_open || menu_control(mc, delta, click)) return;
    const McPage *page = mc->view.page;
    if (click && !page->encoder_press_midi) {
        open_menu(mc);
        return;
    }
    if (delta && page->encoder_ch) {
        mc->encoder_value = (uint8_t)clamp(mc->encoder_value + delta, 0, 127);
        cc_out(mc, page->encoder_ch, page->encoder_cc, mc->encoder_value);
    }
    if (click && page->encoder_ch) {
        mc->encoder_toggle = !mc->encoder_toggle;
        cc_out(mc, page->encoder_ch, page->encoder_toggle, mc->encoder_toggle ? 127 : 0);
    }
}

void mc_controller_power(McController *mc, unsigned supply_mv, unsigned battery_mv, bool charging) {
    const McPage *page = mc->view.page;
    const bool battery_changed = mc->view.battery_mv != battery_mv;
    if (mc->view.charging != charging ||
        ((charging || page->display_battery) && battery_changed) ||
        (page->debug_power && (battery_changed || mc->view.supply_mv != supply_mv))) mc->dirty = true;
    mc->view.supply_mv = supply_mv;
    mc->view.battery_mv = battery_mv;
    mc->view.charging = charging;
}
