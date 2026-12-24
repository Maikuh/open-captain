#include "controller_internal.h"

#include <stdio.h>
#include <string.h>

/* Bank and program feedback counts only on channels the page sends Program Change on. */
static bool kemper_channel(const McController *mc, const uint8_t *bytes, unsigned length) {
    const unsigned kind = bytes[0] & 0xf0u;
    if (!mc->pc_channels || !((length == 3 && kind == 0xb0u) || (length == 2 && kind == 0xc0u))) return true;
    return (mc->pc_channels & (1u << (bytes[0] & 0x0fu))) != 0;
}

void ctl_show_kemper(McController *mc) {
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

void ctl_kemper_poll(McController *mc, uint32_t now) {
    if (!mc->view.page->kemper_player || !mc->platform.midi) return;
    uint8_t message[13];
    const bool connected = mc->kemper.connected;
    const unsigned length = mc_kemper_tick(&mc->kemper, now, message);
    if (length) {
        const McPort port = mc_view_midi_port(&mc->view);
        ctl_send(mc, port, message, length);
        ctl_send(mc, MC_USB, message, length);
    }
    if (connected && !mc->kemper.connected) ctl_show_kemper(mc);
}

typedef struct { McController *mc; McPort port; } Receive;

static bool remote_cc(McController *mc, unsigned cc, unsigned value) {
    if (cc >= 1 && cc <= MC_KEYS && value >= 1 && value <= MC_EVENTS) {
        static const McEvent event[] = {MC_DOWN, MC_HOLD, MC_UP, MC_LONG_UP, MC_DOUBLE};
        ctl_action(mc, cc - 1u, event[value - 1u]);
    } else if (cc >= 16 && cc <= 18 && value == 127) {
        static const McValueOp op[] = {MC_PLAY, MC_STOP, MC_RECORD};
        ctl_track_action(mc, op[cc - 16u], 0);
    } else if (cc == 19 && value) {
        ctl_track_action(mc, MC_SET, value);
    } else if (cc == 20 && value < MC_PAGES) {
        ctl_request_page(mc, MC_SET, value);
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

typedef struct {
    bool matched;
    uint8_t displayed, next; /* One-based. Zero shows the idle color, or leaves the next step alone. */
} SourceMatch;

static SourceMatch match_feedback(const McKeyConfig *key, const uint8_t *bytes) {
    const McKeyFeedback *feedback = &key->feedback;
    const SourceMatch none = {0};
    if (feedback->status != bytes[0]) return none;
    const bool cc = (bytes[0] & 0xf0u) == 0xb0u;
    if (cc && bytes[1] != feedback->number) return none;
    const uint8_t value = cc ? bytes[2] : bytes[1];
    if (feedback->count) {
        for (unsigned step = 0; step < feedback->count; ++step)
            if (feedback->values[step] == value)
                return (SourceMatch){true, (uint8_t)(step + 1u), (uint8_t)((step + 1u) % key->steps + 1u)};
        return none;
    }
    if (cc && value != feedback->on && value != feedback->off) return none;
    const bool on = value == (cc ? feedback->on : feedback->number);
    return (SourceMatch){true, on, key->steps == 2 ? (uint8_t)(on + 1u) : 0};
}

/* The highest-numbered source that is on wins, and the ring falls back to the next one when it turns off. */
static SourceMatch match_sources(McKeyState *state, const McKeyConfig *key, const uint8_t *bytes) {
    const bool cc = (bytes[0] & 0xf0u) == 0xb0u;
    SourceMatch match = match_feedback(key, bytes);
    if (match.matched) state->reported[0] = match.displayed;
    bool combined = false;
    for (unsigned i = 1; i < MC_FEEDBACK_SOURCES; ++i) {
        const McFeedbackSource *source = &key->sources[i - 1u];
        if (!source->status) continue;
        combined = true;
        if (source->status != bytes[0] || (cc && (bytes[1] != source->number ||
            (bytes[2] != source->on && bytes[2] != source->off)))) continue;
        const bool on = cc ? bytes[2] == source->on : bytes[1] == source->number;
        state->reported[i] = on ? (uint8_t)(i + 1u) : 0;
        match.matched = true;
    }
    if (!match.matched || !combined) return match;
    match.displayed = 0;
    for (unsigned i = 0; i < MC_FEEDBACK_SOURCES; ++i)
        if (state->reported[i]) match.displayed = state->reported[i];
    match.next = match.displayed > key->steps ? 0 : (uint8_t)(match.displayed % key->steps + 1u);
    return match;
}

static bool receive_key_feedback(McController *mc, const uint8_t *bytes, unsigned length) {
    const unsigned kind = bytes[0] & 0xf0u;
    if (!((kind == 0xb0u && length == 3) || (kind == 0xc0u && length == 2))) return false;
    bool matched_cc = false;
    /* A scene can reset other switches, so scenes go first and explicit feedback for a stomp wins. */
    for (unsigned n = 0; n < 2u * MC_KEYS; ++n) {
        const unsigned i = n % MC_KEYS;
        if (!(mc->platform.active_keys & (1u << i))) continue;
        const McKeyConfig *key = &mc->view.page->keys[i];
        if ((key->light_mode >= MC_SELECT) != (n < MC_KEYS)) continue;
        McKeyState *state = &mc->keys[i];
        const SourceMatch match = match_sources(state, key, bytes);
        if (!match.matched) continue;
        if (kind == 0xb0u) matched_cc = true;
        if (match.next) {
            if (press_in_flight(state)) state->feedback_step = match.next;
            else state->step = (uint8_t)(match.next - 1u);
        }
        state->triggered = match.displayed != 0;
        state->displayed_step = match.displayed;
        state->rgb_override = false;
        if (match.displayed) ctl_select_scene(mc, i);
        else if (key->light_mode >= MC_SELECT &&
                 mc->selected[key->light_mode - MC_SELECT] == (int)i)
            mc->selected[key->light_mode - MC_SELECT] = -1;
        mc->dirty = true;
    }
    return matched_cc;
}

/* Relative commands and toggles continue from the state the host or rig reports. */
static void sync_state(McController *mc, const uint8_t *bytes, unsigned length) {
    const McPage *page = mc->view.page;
    const unsigned kind = bytes[0] & 0xf0u, channel = bytes[0] & 0x0fu;
    if (length == 3 && kind == 0xb0u) {
        const unsigned number = bytes[1], value = bytes[2];
        const bool known = (mc->toggle_known[channel][number / 8] >> (number % 8)) & 1u;
        /* An echo of the last value sent must not reinterpret a low "on" value as off. */
        if (!known || mc->cc[channel][number] != value) ctl_set_toggle(mc, channel, number, value >= 64);
        mc->cc[channel][number] = (uint8_t)value;
    } else if (length == 2 && kind == 0xc0u && !page->kemper_player) {
        /* The message carries seven bits, so the current group of 128 stays. */
        const unsigned value = mc->program[channel] / 128u * 128u + bytes[1];
        mc->program[channel] = (uint16_t)value;
        if (mc->pending_channel == channel + 1u) mc->pending_channel = 0;
        if (mc->pc_channels && !(mc->pc_channels & (1u << channel))) return;
        mc->view.program = value;
        mc->view.bank = value / page->group_size;
        mc->dirty = true;
    }
}

/* Each page has its own CC number, for hosts whose buttons only send fixed values. */
static bool select_page(McController *mc, const uint8_t *bytes, unsigned length) {
    const McPageSelectCc select = mc->view.page->page_select_cc;
    if (!select.channel || length != 3 || bytes[0] != (0xb0u | (select.channel - 1u)) || bytes[1] < select.first_cc)
        return false;
    const unsigned page = bytes[1] - select.first_cc;
    if (page >= MC_PAGES || !mc->platform.has_page || !mc->platform.has_page(mc->platform.context, page)) return false;
    if (bytes[2]) ctl_request_page(mc, MC_SET, page);
    return true;
}

static bool identify(McController *mc, const uint8_t *bytes, unsigned length) {
    static const uint8_t request[] = {0xf0, 0x7d, 'O', 'C', 6, 0xf7};
    if (length != sizeof(request) || memcmp(bytes, request, sizeof(request)) || !mc->platform.identity) return false;
    uint8_t reply[MC_MIDI_MAX] = {0xf0, 0x7d, 'O', 'C', 7};
    unsigned used = 5;
    for (const char *c = mc->platform.identity; *c && used < sizeof(reply) - 1u; ++c) reply[used++] = (uint8_t)*c & 0x7fu;
    reply[used++] = 0xf7;
    ctl_send(mc, MC_USB, reply, used);
    return true;
}

static void received(void *context, const uint8_t *bytes, unsigned length) {
    const Receive *rx = context;
    McController *mc = rx->mc;
    const McPage *page = mc->view.page;
    if (ctl_is_sysex_fragment(bytes, length)) {
        ctl_thru(mc, rx->port, bytes, length);
        return;
    }
    ctl_log_midi(mc, true, bytes, length);
    static const uint8_t diagnostics[] = {0xf0, 0x7d, 'O', 'C', 1, 0xf7};
    if (rx->port == MC_USB && mc->platform.midi_diagnostics && mc->platform.midi &&
        length == sizeof(diagnostics) && !memcmp(bytes, diagnostics, sizeof(diagnostics))) {
        uint32_t counters[MC_MIDI_DIAGNOSTIC_COUNT];
        mc->platform.midi_diagnostics(mc->platform.context, counters);
        counters[MC_MIDI_PLATFORM_COUNTERS] = mc->dropped_jobs;
        counters[MC_MIDI_PLATFORM_COUNTERS + 1] = mc->thru.cut;
        uint8_t reply[6 + 5 * MC_MIDI_DIAGNOSTIC_COUNT] = {0xf0, 0x7d, 'O', 'C', 2};
        for (unsigned i = 0; i < MC_MIDI_DIAGNOSTIC_COUNT; ++i)
            for (unsigned digit = 0; digit < 5; ++digit)
                reply[5 + i * 5 + digit] = (counters[i] >> (7u * digit)) & 0x7fu;
        reply[sizeof(reply) - 1] = 0xf7;
        ctl_send(mc, MC_USB, reply, sizeof(reply));
        return;
    }
    if (rx->port == MC_USB && identify(mc, bytes, length)) return;
    if (rx->port == MC_USB && ctl_live_request(mc, bytes, length)) return;
    if (length == 1 && mc->clock.mode != MC_CLOCK_OFF) {
        const McPort input = ctl_clock_input(mc);
        if (rx->port == input) {
            mc_clock_receive(&mc->clock, bytes[0]);
            if (bytes[0] == 0xfa || bytes[0] == 0xfc) ctl_requeue_loop(mc);
            if (bytes[0] == 0xf8) ctl_capture_clock_pulse(mc);
        }
        else if (bytes[0] == 0xf8) return;
    }
    if (length == 3 && page->display_text_ch && mc->view.menu_controls != MC_MENU_TAP_HOLD &&
        bytes[0] == (0xb0u | (page->display_text_ch - 1u)) &&
        receive_host_text(mc, rx->port, bytes[1], bytes[2])) return;
    const bool feedback_cc = receive_key_feedback(mc, bytes, length);
    if (!feedback_cc && select_page(mc, bytes, length)) return;
    if (page->external && !feedback_cc &&
        ((length == 3 && bytes[0] == (0xb0u | (page->external_ch - 1u)) &&
          remote_cc(mc, bytes[1], bytes[2])) || remote_rgb(mc, bytes, length))) return;
    sync_state(mc, bytes, length);
    if (length == 3 && (bytes[0] & 0xf0u) == 0xb0) {
        const unsigned channel = bytes[0] & 0x0fu;
        uint8_t *known = &mc->known_cc[channel][bytes[1]];
        if (*known != bytes[2]) {
            *known = bytes[2];
            for (unsigned i = 0; i < 2; ++i) {
                const McExpression *exp = &mc->expressions[i];
                if (exp->pickup && exp->channel == channel + 1u && exp->cc == bytes[1]) ctl_reset_expression(mc, i);
            }
        }
    }
    if (mc->view.page->kemper_player && kemper_channel(mc, bytes, length) &&
        mc_kemper_receive(&mc->kemper, bytes, length, mc->now)) {
        if ((bytes[0] & 0xf0u) == 0xc0) {
            mc->program[bytes[0] & 0x0fu] = mc->kemper.rig;
            mc->pending_channel = 0;
        }
        ctl_show_kemper(mc);
        /* Bank and program changes may be for other gear, so they still pass through. */
        if (bytes[0] == 0xf0) return;
    }
    ctl_thru(mc, rx->port, bytes, length);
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
        ctl_thru_source_lost(mc, port);
    }
    if (port == ctl_clock_input(mc)) {
        mc_clock_input_lost(&mc->clock);
        ctl_requeue_loop(mc);
    }
}
