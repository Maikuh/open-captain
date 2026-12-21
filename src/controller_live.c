#include "controller_internal.h"

#include <string.h>

/* The Preset Editor renews its subscription every couple of seconds, so reports stop soon after it closes. */
enum { LEASE_MS = 5000, REPORT_INTERVAL_MS = 20 };
enum { LIVE_REQUEST = 3, LIVE_STATE = 4, LIVE_RING = 5 };

bool ctl_live_request(McController *mc, const uint8_t *bytes, unsigned length) {
    static const uint8_t request[] = {0xf0, 0x7d, 'O', 'C', LIVE_REQUEST};
    if (length != sizeof(request) + 2u || memcmp(bytes, request, sizeof(request))) return false;
    McLive *live = &mc->live;
    if (!bytes[5]) live->active = false;
    else {
        if (!live->active) *live = (McLive){.active = true, .reported_at = mc->now - REPORT_INTERVAL_MS};
        live->renewed_at = mc->now;
    }
    return true;
}

static void report_state(McController *mc) {
    const McPage *page = mc->view.page;
    const uint8_t state[MC_LIVE_STATE] = {(uint8_t)mc->view.page_index, mc->view.held_keys & 0x7fu,
        (uint8_t)(mc->view.held_keys >> 7), page->external ? page->external_ch : 0, page->led_brightness};
    McLive *live = &mc->live;
    if (live->state_known && !memcmp(live->state, state, sizeof(state))) return;
    memcpy(live->state, state, sizeof(state));
    live->state_known = true;
    uint8_t message[6 + MC_LIVE_STATE] = {0xf0, 0x7d, 'O', 'C', LIVE_STATE};
    memcpy(message + 5, state, sizeof(state));
    message[sizeof(message) - 1u] = 0xf7;
    ctl_send(mc, MC_USB, message, sizeof(message));
}

static void report_ring(McController *mc, unsigned key) {
    McLive *live = &mc->live;
    if ((live->rings_known & (1u << key)) && !memcmp(live->leds[key], mc->view.leds[key], sizeof(live->leds[key]))) return;
    memcpy(live->leds[key], mc->view.leds[key], sizeof(live->leds[key]));
    live->rings_known |= (uint16_t)(1u << key);
    uint8_t message[16] = {0xf0, 0x7d, 'O', 'C', LIVE_RING, (uint8_t)(key + 1u)};
    for (unsigned led = 0; led < 3; ++led)
        for (unsigned channel = 0; channel < 3; ++channel)
            message[6 + led * 3 + channel] = (uint8_t)(mc->view.leds[key][led] >> (17u - 8u * channel)) & 0x7fu;
    message[sizeof(message) - 1u] = 0xf7;
    ctl_send(mc, MC_USB, message, sizeof(message));
}

void ctl_live_poll(McController *mc) {
    McLive *live = &mc->live;
    if (!live->active) return;
    if (mc->now - live->renewed_at >= LEASE_MS) {
        live->active = false;
        return;
    }
    if (mc->now - live->reported_at < REPORT_INTERVAL_MS || mc->thru.streams[MC_USB].source) return;
    live->reported_at = mc->now;
    report_state(mc);
    for (unsigned key = 0; key < MC_KEYS; ++key)
        if (mc->platform.active_keys & (1u << key)) report_ring(mc, key);
}
