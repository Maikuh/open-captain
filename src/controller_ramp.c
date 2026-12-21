#include "controller_internal.h"

#include <string.h>

enum { RAMP_INTERVAL_MS = 10, NO_OWNER = UINT8_MAX };

/* The switch whose release ends the ramp. Ramps on release gestures and expression endpoints have none. */
static uint8_t ramp_owner(const McController *mc, unsigned command) {
    static const McEvent pressed[] = {MC_DOWN, MC_HOLD, MC_DOUBLE};
    const McPage *page = mc->view.page;
    for (unsigned key = 0; key < MC_KEYS; ++key)
        for (unsigned step = 0; step < page->keys[key].steps; ++step)
            for (unsigned e = 0; e < sizeof(pressed) / sizeof(pressed[0]); ++e)
                for (unsigned id = page->keys[key].events[step][pressed[e]].first; id; id = page->commands[id].next)
                    if (id == command) return (uint8_t)key;
    return NO_OWNER;
}

static void send_ramp(McController *mc, McRamp *ramp, bool force) {
    const McCommand *command = &mc->view.page->commands[ramp->command];
    const uint8_t *range = mc->view.page->payload + command->data;
    const int span = (int)range[1] - range[0], duration = command->value;
    const int half = span < 0 ? -duration / 2 : duration / 2;
    const uint8_t value = (uint8_t)(range[0] + (span * (int)ramp->position + half) / duration);
    if (!force && (value == ramp->last || mc->now - ramp->sent_at < RAMP_INTERVAL_MS)) return;
    ramp->last = value;
    ramp->sent_at = mc->now;
    mc->cc[command->channel - 1u][command->number] = value;
    ctl_cc_out(mc, command->channel, command->number, value);
}

void ctl_start_ramp(McController *mc, unsigned id) {
    const McCommand *command = &mc->view.page->commands[id];
    const uint8_t owner = ramp_owner(mc, id);
    /* A delay before the ramp can outlast the press. */
    if (owner != NO_OWNER && !mc->keys[owner].pressed) return;
    McRamp *slot = NULL;
    for (unsigned i = 0; i < MC_RAMPS; ++i) {
        McRamp *ramp = &mc->ramps[i];
        if (!ramp->command) {
            if (!slot) slot = ramp;
            continue;
        }
        const McCommand *other = &mc->view.page->commands[ramp->command];
        if (ramp->command == id && ramp->reversing) {
            ramp->reversing = false;
            return;
        }
        if (other->channel == command->channel && other->number == command->number) {
            slot = ramp;
            break;
        }
    }
    if (!slot) {
        ++mc->dropped_jobs;
        return;
    }
    *slot = (McRamp){.command = (uint16_t)id, .owner = owner, .updated_at = mc->now};
    send_ramp(mc, slot, true);
}

void ctl_release_ramps(McController *mc, unsigned key) {
    for (unsigned i = 0; i < MC_RAMPS; ++i) {
        McRamp *ramp = &mc->ramps[i];
        if (!ramp->command || ramp->owner != key) continue;
        const McRampRelease release = mc->view.page->commands[ramp->command].op;
        if (release == MC_RAMP_REVERSE) {
            ramp->reversing = true;
            continue;
        }
        if (release == MC_RAMP_RESET) {
            ramp->position = 0;
            send_ramp(mc, ramp, true);
        }
        ramp->command = 0;
    }
}

void ctl_cancel_ramps(McController *mc) {
    memset(mc->ramps, 0, sizeof(mc->ramps));
}

void ctl_poll_ramps(McController *mc) {
    for (unsigned i = 0; i < MC_RAMPS; ++i) {
        McRamp *ramp = &mc->ramps[i];
        if (!ramp->command) continue;
        const uint32_t elapsed = mc->now - ramp->updated_at, duration = mc->view.page->commands[ramp->command].value;
        ramp->updated_at = mc->now;
        const uint32_t left = ramp->reversing ? ramp->position : duration - ramp->position;
        const uint32_t moved = elapsed < left ? elapsed : left;
        const bool finished = elapsed >= left;
        if (ramp->reversing) ramp->position -= moved;
        else ramp->position += moved;
        send_ramp(mc, ramp, finished && moved);
        if (finished && (ramp->reversing || ramp->owner == NO_OWNER)) ramp->command = 0;
    }
}
