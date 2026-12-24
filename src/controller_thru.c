#include "controller_internal.h"

#include <string.h>

/* SysEx longer than MC_MIDI_MAX passes through in fragments. Until it ends, other messages for
   the same output wait here, because only real-time bytes may appear inside a SysEx message. */

enum { STREAM_TIMEOUT_MS = 1000, ENTRY_HEADER = 2 };

bool ctl_is_sysex_fragment(const uint8_t *bytes, unsigned length) {
    return bytes[0] < 0x80u || bytes[0] == 0xf7u || (bytes[0] == 0xf0u && bytes[length - 1u] != 0xf7u);
}

static void send_now(McController *mc, McPort port, const uint8_t *bytes, unsigned length) {
    mc->platform.midi(mc->platform.context, port, bytes, length);
}

void ctl_send(McController *mc, McPort port, const uint8_t *bytes, unsigned length) {
    McThru *thru = &mc->thru;
    if (!mc->platform.midi) return;
    if (!thru->streams[port].source || bytes[0] >= 0xf8u) {
        send_now(mc, port, bytes, length);
        return;
    }
    if (thru->held_used + ENTRY_HEADER + length > sizeof(thru->held)) {
        ++thru->cut;
        return;
    }
    uint8_t *entry = thru->held + thru->held_used;
    entry[0] = (uint8_t)port;
    entry[1] = (uint8_t)length;
    memcpy(entry + ENTRY_HEADER, bytes, length);
    thru->held_used = (uint16_t)(thru->held_used + ENTRY_HEADER + length);
}

static void send_held(McController *mc, McPort port) {
    McThru *thru = &mc->thru;
    unsigned kept = 0;
    for (unsigned at = 0; at < thru->held_used;) {
        uint8_t *entry = thru->held + at;
        const unsigned size = ENTRY_HEADER + entry[1];
        if (entry[0] == port) send_now(mc, port, entry + ENTRY_HEADER, entry[1]);
        else {
            memmove(thru->held + kept, entry, size);
            kept += size;
        }
        at += size;
    }
    thru->held_used = (uint16_t)kept;
}

static void end_stream(McController *mc, McPort target, bool cut) {
    if (cut) {
        send_now(mc, target, (const uint8_t[]){0xf7}, 1);
        ++mc->thru.cut;
    }
    mc->thru.streams[target].source = 0;
    send_held(mc, target);
}

static void thru_to(McController *mc, McPort from, McPort target, const uint8_t *bytes, unsigned length) {
    if (!ctl_is_sysex_fragment(bytes, length)) {
        ctl_send(mc, target, bytes, length);
        return;
    }
    McSysExStream *stream = &mc->thru.streams[target];
    const uint8_t source = (uint8_t)(from + 1u);
    if (bytes[0] == 0xf0u) {
        if (stream->source) {
            ++mc->thru.cut;
            return;
        }
        stream->source = source;
    } else if (stream->source != source) return;
    stream->at = mc->now;
    if (mc->platform.midi_room && !mc->platform.midi_room(mc->platform.context, target, length)) {
        end_stream(mc, target, true);
        return;
    }
    send_now(mc, target, bytes, length);
    if (bytes[length - 1u] == 0xf7u) end_stream(mc, target, false);
}

void ctl_thru(McController *mc, McPort from, const uint8_t *bytes, unsigned length) {
    const McPage *page = mc->view.page;
    if (!page->through || !mc->platform.midi) return;
    thru_to(mc, from, from == MC_USB ? mc_view_midi_port(&mc->view) : MC_USB, bytes, length);
    if (page->din_through && from == MC_DIN) thru_to(mc, from, MC_DIN, bytes, length);
}

void ctl_thru_source_lost(McController *mc, McPort from) {
    for (unsigned port = 0; port < MC_PORTS; ++port)
        if (mc->thru.streams[port].source == from + 1u) end_stream(mc, (McPort)port, true);
}

void ctl_thru_panic(McController *mc) {
    mc->thru.held_used = 0;
    for (unsigned port = 0; port < MC_PORTS; ++port) ctl_thru_source_lost(mc, (McPort)port);
}

void ctl_thru_poll(McController *mc) {
    for (unsigned port = 0; port < MC_PORTS; ++port) {
        const McSysExStream *stream = &mc->thru.streams[port];
        if (stream->source && mc->now - stream->at >= STREAM_TIMEOUT_MS) end_stream(mc, (McPort)port, true);
    }
}
