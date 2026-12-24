#include "controller_internal.h"

#include <stdio.h>
#include <string.h>

enum { DEBOUNCE_MS = 15, TAP_TIMEOUT_MS = 3000, MIDI_FEEDBACK_MS = 3000 };

static bool reached(uint32_t now, uint32_t deadline) {
    return (uint32_t)(now - deadline) < UINT32_C(0x80000000);
}

static void show_midi(McController *mc, const uint8_t *bytes, unsigned length) {
    mc_midi_summary(mc->view.midi_feedback, sizeof(mc->view.midi_feedback), bytes, length);
    mc->midi_feedback_at = mc->now;
    mc->dirty = true;
}

void ctl_log_midi(McController *mc, bool incoming, const uint8_t *bytes, unsigned length) {
    if (!mc->view.page->display_midi_log || bytes[0] >= 0xf8) return;
    McMidiLogLine *lines = mc->view.midi_log;
    unsigned used = 0;
    while (used < MC_MIDI_LOG && lines[used].text[0]) ++used;
    if (used == MC_MIDI_LOG) memmove(lines, lines + 1, (--used) * sizeof(lines[0]));
    mc_midi_log_line(&lines[used], incoming, bytes, length);
    mc->dirty = true;
}

void ctl_out(McController *mc, const uint8_t *bytes, unsigned length) {
    if (!mc->platform.midi) return;
    if (length == 3 && (bytes[0] & 0xf0u) == 0xb0)
        mc->known_cc[bytes[0] & 0x0fu][bytes[1]] = bytes[2];
    ctl_send(mc, MC_USB, bytes, length);
    ctl_send(mc, mc_view_midi_port(&mc->view), bytes, length);
    ctl_log_midi(mc, false, bytes, length);
    if (mc->command_midi) show_midi(mc, bytes, length);
    ctl_remember_recording(mc, bytes, length);
}

void ctl_cc_out(McController *mc, unsigned channel, unsigned number, unsigned value) {
    const uint8_t bytes[] = {(uint8_t)(0xb0u | (channel - 1u)), (uint8_t)number, (uint8_t)value};
    ctl_out(mc, bytes, sizeof(bytes));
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

void ctl_queue(McController *mc, unsigned command) {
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

static void reset_key(McController *mc, unsigned index) {
    const McPage *page = mc->view.page;
    McKeyState *state = &mc->keys[index];
    if (press_in_flight(state)) state->feedback_step = 1;
    else state->step = 0;
    state->displayed_step = 0;
    state->triggered = state->rgb_override = false;
    for (unsigned step = 0; step < page->keys[index].steps; ++step) {
        for (unsigned event = 0; event < MC_EVENTS; ++event) {
            for (uint16_t id = page->keys[index].events[step][event].first; id; id = page->commands[id].next) {
                const McCommand *command = &page->commands[id];
                if (command->opcode != MC_CMD_TOGGLE) continue;
                ctl_set_toggle(mc, command->channel - 1u, command->number, false);
                mc->cc[command->channel - 1u][command->number] = 0;
            }
        }
    }
}

void ctl_select_scene(McController *mc, unsigned index) {
    const McPage *page = mc->view.page;
    const unsigned mode = page->keys[index].light_mode;
    if (mode < MC_SELECT) return;
    if (mc->selected[mode - MC_SELECT] != (int)index) {
        for (unsigned i = 0; i < MC_KEYS; ++i)
            if (i != index && page->keys[i].reset_mode == mode) reset_key(mc, i);
    }
    mc->selected[mode - MC_SELECT] = (int8_t)index;
    for (unsigned i = 0; i < MC_KEYS; ++i) {
        if (i != index && page->keys[i].light_mode == mode && !page->keys[i].host_light) {
            McKeyState *other = &mc->keys[i];
            if (press_in_flight(other)) other->feedback_step = 1;
            else other->step = 0;
            other->displayed_step = 0;
            other->triggered = other->rgb_override = false;
        }
    }
}

/* The gesture that carries a step's main action: press, or short release when only that is assigned. */
static McEvent main_event(const McKeyConfig *config, unsigned step) {
    const McList *press = &config->events[step][MC_DOWN];
    const McList *release = &config->events[step][MC_UP];
    return press->first || press->name || !(release->first || release->name) ? MC_DOWN : MC_UP;
}

/* A hold or long release on a scene switch is a separate action, so it leaves the scene alone. */
static bool updates_light(const McKeyConfig *config, unsigned step, McEvent event) {
    const bool assigned = config->events[step][event].first != 0;
    if (config->light_mode < MC_SELECT) return event == MC_DOWN || assigned;
    return event == main_event(config, step) || (event == MC_UP && assigned);
}

void ctl_action(McController *mc, unsigned index, McEvent event) {
    if (!(mc->platform.active_keys & (1u << index))) return;
    const McPage *page = mc->view.page;
    McKeyState *state = &mc->keys[index];
    const McKeyConfig *config = &page->keys[index];
    const McList *list = &config->events[state->step][event];
    if (!config->host_light && updates_light(config, state->step, event) && !(config->feedback.count && state->feedback_step)) {
        state->triggered = true;
        state->displayed_step = (uint8_t)(state->step + 1u);
        state->rgb_override = false;
        ctl_select_scene(mc, index);
    }
    if (config->light_mode == MC_TAP && event == main_event(config, state->step)) {
        const uint32_t elapsed = mc->now - state->tap_at;
        if (state->tap_at && elapsed >= 120 && elapsed <= TAP_TIMEOUT_MS) ctl_local_tap(mc, elapsed);
        state->tap_at = mc->now ? mc->now : 1;
    }
    if (list->name) {
        snprintf(mc->view.action, sizeof(mc->view.action), "%s", page->payload + list->name);
    }
    if (list->first || list->name) mc->view.midi_feedback[0] = 0;
    ctl_queue(mc, list->first);
    if (event == MC_DOWN || event == MC_HOLD) state->pressed = true;
    if (event == MC_UP || event == MC_LONG_UP || event == MC_DOUBLE) {
        state->pressed = false;
        ctl_release_ramps(mc, index);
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

static uint16_t gesture_toggle(const McPage *page, unsigned index, bool long_gesture) {
    const McKeyConfig *key = &page->keys[index];
    const McEvent events[2] = {long_gesture ? MC_HOLD : MC_DOWN, long_gesture ? MC_LONG_UP : MC_UP};
    for (unsigned step = 0; step < key->steps; ++step)
        for (unsigned e = 0; e < 2; ++e)
            for (uint16_t id = key->events[step][events[e]].first; id; id = page->commands[id].next)
                if (page->commands[id].opcode == MC_CMD_TOGGLE) return id;
    return 0;
}

static bool toggle_is_on(const McController *mc, const McCommand *command) {
    const unsigned channel = command->channel - 1u, number = command->number;
    const int effect = mc->view.page->kemper_player ? mc_kemper_effect_for_cc(number) : -1;
    if (effect >= 0 && (mc->kemper.effect_known & (1u << effect)))
        return (mc->kemper.effect_enabled >> effect) & 1u;
    return (mc->toggle_on[channel][number / 8] >> (number % 8)) & 1u;
}

static void set_page(McController *mc, McPage *page) {
    mc->view.page = page;
    for (unsigned i = 0; i < MC_KEYS; ++i) mc->key_effect[i] = (int8_t)key_effect(page, i);
    for (unsigned i = 0; i < MC_KEYS; ++i)
        for (unsigned g = 0; g < 2; ++g)
            mc->gesture_toggle[i][g] = page->keys[i].split_leds ? gesture_toggle(page, i, g) : 0;
    mc->pc_channels = 0;
    for (unsigned i = 1; i < page->command_count; ++i) {
        const McCommand *command = &page->commands[i];
        if (command->opcode == MC_CMD_PC) mc->pc_channels |= (uint16_t)(1u << (command->channel - 1u));
    }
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
    memset(mc->view.midi_log, 0, sizeof(mc->view.midi_log));
    memset(mc->host_text, 0, sizeof(mc->host_text));
    mc->view.tuner_active = false;
    mc->view.page_error = false;
    mc->view.picker_open = false;
    mc->view.menu_open = false;
    mc->view.setting_open = false;
    mc->tap_valid = false;
    ctl_cancel_ramps(mc);
    mc->pending_channel = 0;
    mc_kemper_init(&mc->kemper, mc->now);
    mc->expressions[0] = candidate->expression[0];
    mc->expressions[1] = candidate->expression[1];
    for (unsigned i = 0; i < 2; ++i) ctl_reset_expression(mc, i);
    memset(mc->toggle_on, 0, sizeof(mc->toggle_on));
    memset(mc->toggle_known, 0, sizeof(mc->toggle_known));
    memset(mc->cc, 0, sizeof(mc->cc));
    memset(mc->selected, -1, sizeof(mc->selected));
    for (unsigned i = 0; i < 16; ++i) mc->program[i] = candidate->pc_open;
    for (unsigned i = 0; i < MC_KEYS; ++i) {
        McKeyState *key = &mc->keys[i];
        key->step = key->displayed_step = key->feedback_step = 0;
        key->tap_at = 0;
        key->double_pending = false;
        memset(key->reported, 0, sizeof(key->reported));
        key->eligible = key->held = key->menu_press = key->triggered = key->rgb_override = key->pressed = false;
    }
    mc->dirty = true;
    return true;
}

void ctl_request_page(McController *mc, McValueOp op, unsigned value) {
    const unsigned current = mc->pending_page == MC_NO_PAGE ? mc->view.page_index : mc->pending_page;
    const unsigned page = mc_page_target(current, op, value, mc->platform.has_page,
                                         mc->platform.context);
    if (page != MC_NO_PAGE) {
        mc->pending_page = page == mc->view.page_index ? MC_NO_PAGE : (uint8_t)page;
    }
}

void ctl_disarm_keys(McController *mc) {
    for (unsigned i = 0; i < MC_KEYS; ++i) {
        McKeyState *state = &mc->keys[i];
        if (state->feedback_step) state->step = state->feedback_step - 1u;
        state->feedback_step = 0;
        state->eligible = state->menu_press = state->double_pending = false;
    }
}

/* Bank steps past either end keep the current value, so the slot within the bank never changes. */
static int moved(McValueOp op, int current, int width, unsigned value, int maximum) {
    switch (op) {
        case MC_INC: return current + 1;
        case MC_DEC: return current - 1;
        case MC_BANK_INC: return current + width <= maximum ? current + width : current;
        case MC_BANK_DEC: return current >= width ? current - width : current;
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
        if (command->opcode == MC_CMD_MIDI) ctl_out(mc, page->payload + command->data, command->size);
        index = command->next;
    }
}

static void show_program(McController *mc, unsigned value) {
    mc->view.program = value;
    mc->view.bank = value / mc->view.page->group_size;
    mc->dirty = true;
}

static void bank_label(const McController *mc, unsigned program, char label[32]) {
    const McPage *page = mc->view.page;
    snprintf(label, 32, "Bank %u", program / page->group_size + page->bank_offset);
}

static void program(McController *mc, const McCommand *command) {
    const McPage *page = mc->view.page;
    const unsigned channel = command->channel - 1u;
    const int maximum = (int)mc_page_max_program(page);
    const int previous = mc->program[channel];
    const bool pending = mc->pending_channel == command->channel;
    const bool bank_step = command->op == MC_BANK_INC || command->op == MC_BANK_DEC;
    const int base = pending && (bank_step || command->op == MC_AUTO) ? mc->pending_program : previous;
    const unsigned value = (unsigned)clamp(moved(command->op, base, page->group_size,
                                                command->value, maximum), 0, maximum);
    if (page->bank_preselect && bank_step) {
        mc->pending_channel = command->channel;
        mc->pending_program = (uint16_t)value;
        show_program(mc, value);
        bank_label(mc, value, mc->view.action);
        return;
    }
    if (mc->pending_channel) {
        mc->pending_channel = 0;
        char label[sizeof(mc->view.action)];
        bank_label(mc, mc->pending_program, label);
        if (!strcmp(mc->view.action, label)) mc->view.action[0] = 0;
    }
    const unsigned bank = value / 128u;
    mc->program[channel] = (uint16_t)value;
    if (page->kemper_player) mc_kemper_set_rig(&mc->kemper, value);
    show_program(mc, value);
    if (bank != (unsigned)previous / 128u) {
        if (bank < 10 && page->pc_groups[bank].first) bank_messages(mc, bank);
        else if (page->kemper_player) ctl_cc_out(mc, command->channel, 32, bank);
    }
    const uint8_t bytes[] = {(uint8_t)(0xc0u | channel), (uint8_t)(value & 127u)};
    ctl_out(mc, bytes, sizeof(bytes));
}

void ctl_set_toggle(McController *mc, unsigned channel, unsigned number, bool on) {
    const uint8_t bit = (uint8_t)(1u << (number % 8));
    mc->toggle_known[channel][number / 8] |= bit;
    if (on) mc->toggle_on[channel][number / 8] |= bit;
    else mc->toggle_on[channel][number / 8] &= (uint8_t)~bit;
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
            ctl_cc_out(mc, command->channel, number, (unsigned)value);
            return;
        }
        const unsigned bit = 1u << (number % 8);
        /* The first press sends the assigned value, later ones the opposite of the current state. */
        if (mc->toggle_known[channel][number / 8] & bit) {
            const bool on = (mc->toggle_on[channel][number / 8] & bit) != 0;
            value = on ? 0 : value ? value : 127;
        }
        ctl_set_toggle(mc, channel, number, value != 0);
    } else if (command->op == MC_AUTO_TAP) {
        const McPage *page = mc->view.page;
        const uint32_t elapsed = mc->now - mc->tap_at;
        const bool valid = mc->tap_valid;
        mc->tap_at = mc->now;
        mc->tap_valid = true;
        if (!valid || elapsed < 120 || elapsed > TAP_TIMEOUT_MS) return;
        ctl_local_tap(mc, elapsed);
        const int low = page->tap_min, high = page->tap_max;
        if (high <= low) return;
        const int range = high - low;
        value = ((clamp((int)(60000u / elapsed), low, high) - low) * 127 + range / 2) / range;
    } else {
        const unsigned width = mc->view.page->cc_group[number];
        value = moved(command->op, mc->cc[channel][number], width ? (int)width : 1, command->value, 127);
    }
    value = clamp(value, 0, 127);
    mc->cc[channel][number] = (uint8_t)value;
    ctl_cc_out(mc, command->channel, number, (unsigned)value);
}

static void system_common(McController *mc, const McCommand *command) {
    const bool spp = command->opcode == MC_CMD_SONG_POSITION;
    const uint16_t previous = spp ? mc->song_position : mc->song;
    if (command->op == MC_RESET) {
        if (spp) mc->song_position = 0;
        else mc->song = 0;
        return;
    }
    const int maximum = spp ? 16383 : 127;
    const unsigned value = (unsigned)clamp(moved(command->op, previous, 1, command->value, maximum), 0, maximum);
    if (spp) mc->song_position = (uint16_t)value;
    else mc->song = (uint8_t)value;
    const uint8_t bytes[] = {spp ? 0xf2 : 0xf3, (uint8_t)(value & 127u), (uint8_t)(value >> 7)};
    ctl_out(mc, bytes, spp ? 3 : 2);
}

static bool command_run(McController *mc, const McCommand *command) {
    const uint8_t *data = mc->view.page->payload + command->data;
    switch (command->opcode) {
        case MC_CMD_MIDI: ctl_out(mc, data, command->size); break;
        case MC_CMD_PC: program(mc, command); break;
        case MC_CMD_CC:
        case MC_CMD_TOGGLE: control_change(mc, command); break;
        case MC_CMD_RAMP: ctl_start_ramp(mc, (unsigned)(command - mc->view.page->commands)); break;
        case MC_CMD_PAGE: ctl_request_page(mc, command->op, command->value); break;
        case MC_CMD_PAGE_PICKER: ctl_picker_open(mc); break;
        case MC_CMD_MENU: ctl_open_menu(mc); break;
        case MC_CMD_PANIC:
            ctl_track_panic(mc);
            ctl_cancel_ramps(mc);
            ctl_thru_panic(mc);
            ctl_disarm_keys(mc);
            mc->read_job = mc->write_job;
            mc->pending_page = MC_NO_PAGE;
            if (mc->platform.midi_panic) mc->platform.midi_panic(mc->platform.context);
            for (unsigned i = 0; i < MC_PANIC_MESSAGES; ++i) {
                uint8_t bytes[3];
                mc_midi_panic_message(i, bytes);
                if (mc->platform.midi_panic) mc->known_cc[bytes[0] & 15u][bytes[1]] = 0;
                else ctl_out(mc, bytes, sizeof(bytes));
            }
            mc->view.midi_feedback[0] = 0;
            snprintf(mc->view.action, sizeof(mc->view.action), "MIDI panic");
            return false;
        case MC_CMD_TRACK: ctl_track_action(mc, command->op, command->value); break;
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
            ctl_reset_expression(mc, command->number);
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
                ctl_send(mc, MC_USB, bytes, sizeof(bytes));
                ctl_send(mc, port, bytes, sizeof(bytes));
                show_midi(mc, bytes, sizeof(bytes));
            }
        } else {
            mc->view.page_error = true;
            mc->dirty = true;
        }
    }
}

static bool has_long_actions(const McController *mc, unsigned index) {
    const McList *events = mc->view.page->keys[index].events[mc->keys[index].step];
    return events[MC_HOLD].first || events[MC_HOLD].name || events[MC_LONG_UP].first || events[MC_LONG_UP].name;
}

static void finish_press(McController *mc, unsigned index, McEvent event) {
    McKeyState *state = &mc->keys[index];
    state->eligible = state->double_pending = false;
    ctl_action(mc, index, event);
    if (state->feedback_step) state->step = state->feedback_step - 1u;
    state->feedback_step = 0;
}

static void release(McController *mc, unsigned index) {
    McKeyState *state = &mc->keys[index];
    const McList *second = &mc->view.page->keys[index].events[state->step][MC_DOUBLE];
    if (!state->held && (second->first || second->name)) {
        state->eligible = false;
        state->double_pending = true;
        state->released_at = mc->now;
        return;
    }
    finish_press(mc, index, state->held && has_long_actions(mc, index) ? MC_LONG_UP : MC_UP);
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
            if (!state->stable) {
                state->pressed = false;
                ctl_release_ramps(mc, i);
            }
            if (state->stable && state->double_pending) {
                finish_press(mc, i, MC_DOUBLE);
                state->pressed = true;
            } else if (state->stable) {
                state->down_since = mc->now;
                state->held = false;
                state->eligible = !mc->view.picker_open && !mc->view.menu_open;
                state->menu_press = !state->eligible && mc->view.menu_controls == MC_MENU_TAP_HOLD && i == 0;
                if (state->eligible) ctl_action(mc, i, MC_DOWN);
                else if (!state->menu_press) ctl_menu_switch(mc, (uint16_t)(1u << i));
            } else if (state->menu_press) {
                state->menu_press = false;
                ctl_menu_tap_hold(mc, mc->now - state->down_since);
            } else if (state->eligible) {
                release(mc, i);
            }
        }
        /* A press that is still debouncing may complete the pair. */
        if (state->double_pending && !state->raw && mc->now - state->released_at >= mc->view.page->double_ms)
            finish_press(mc, i, MC_UP);
        if (state->stable && state->eligible && !state->held &&
            mc->now - state->down_since >= mc->view.page->long_ms) {
            state->held = true;
            ctl_action(mc, i, MC_HOLD);
        }
    }
}

static uint32_t scaled(uint32_t rgb, unsigned percent) {
    const uint32_t red = ((rgb >> 16) & 255u) * percent / 100u;
    const uint32_t green = ((rgb >> 8) & 255u) * percent / 100u;
    const uint32_t blue = (rgb & 255u) * percent / 100u;
    return red << 16 | green << 8 | blue;
}

static unsigned animation_phase(const McController *mc, McAnimation animation) {
    if (!animation.period_ms && mc->clock.mode != MC_CLOCK_OFF && mc->view.bpm)
        return mc_clock_beat_phase(&mc->clock);
    const uint32_t beat_ms = mc->view.bpm ? mc->clock.local_beat_us / 1000u : 0;
    const uint32_t period = animation.period_ms ? animation.period_ms : beat_ms ? beat_ms : MC_ANIM_DEFAULT_MS;
    return mc->now % period * MC_BEAT_PHASES / period;
}

static unsigned animated_light(const McController *mc, McAnimation animation, unsigned led, unsigned light) {
    if (animation.mode == MC_ANIM_NONE) return light;
    const unsigned phase = animation_phase(mc, animation);
    if (animation.mode == MC_ANIM_FLASH) return phase < MC_BEAT_PHASES / 2u ? light : 0;
    return phase * 3u / MC_BEAT_PHASES == led ? light : light / 8u;
}

static void display(McController *mc) {
    const McPage *page = mc->view.page;
    bool changed = mc->dirty;
    for (unsigned i = 0; i < MC_KEYS; ++i) {
        const McKeyConfig *key = &page->keys[i];
        const McKeyState *state = &mc->keys[i];
        unsigned step = state->triggered ? state->displayed_step : 0;
        if (!key->host_light &&
            (key->light_mode == MC_MOMENTARY || key->light_mode == MC_MOMENTARY_INVERSE)) {
            const bool lit = state->pressed == (key->light_mode == MC_MOMENTARY);
            step = lit ? state->step + 1u : 0;
        }
        unsigned light = page->led_brightness;
        const bool unselected = key->light_mode >= MC_SELECT &&
                                mc->selected[key->light_mode - MC_SELECT] != (int)i;
        if (unselected) {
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
        for (unsigned led = 0; led < 3; ++led) {
            unsigned shown = step;
            if (key->split_leds && key->light_mode < MC_SELECT) {
                const uint16_t toggle = mc->gesture_toggle[i][(key->led_gestures >> led) & 1u];
                shown = toggle && toggle_is_on(mc, &page->commands[toggle]) ? 1 : 0;
            }
            const McAnimation animation = unselected ? (McAnimation){0} : key->animations[shown];
            if (!(key->color_set & (1u << shown))) shown = 0;
            const uint32_t color = state->rgb_override ? scaled(state->override[led], page->led_brightness)
                                                      : scaled(key->colors[shown][led], animated_light(mc, animation, led, light));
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
        mc->keys[i].eligible = mc->keys[i].held = mc->keys[i].menu_press = mc->keys[i].pressed = false;
        mc->keys[i].double_pending = false;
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

void mc_controller_poll(McController *mc, uint16_t keys, uint32_t now) {
    mc->now = now;
    if (mc->view.midi_feedback[0] && now - mc->midi_feedback_at >= MIDI_FEEDBACK_MS) {
        mc->view.midi_feedback[0] = 0;
        mc->dirty = true;
    }
    if (!mc->view.calibration_open) scan(mc, keys & mc->platform.active_keys);
    ctl_play_track(mc);
    jobs(mc);
    ctl_poll_ramps(mc);
    ctl_thru_poll(mc);
    ctl_kemper_poll(mc, now);
    display(mc);
    ctl_live_poll(mc);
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
