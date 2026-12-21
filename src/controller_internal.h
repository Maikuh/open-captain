#ifndef CAPTAIN_CONTROLLER_INTERNAL_H
#define CAPTAIN_CONTROLLER_INTERNAL_H

/* Shared between the controller units; not part of the public controller API. */

#include "captain/controller.h"

static inline int clamp(int value, int low, int high) {
    if (value < low) return low;
    return value > high ? high : value;
}

/* Between a press and the end of its gesture, when a step change has to wait. */
static inline bool press_in_flight(const McKeyState *state) {
    return (state->stable && state->eligible) || state->double_pending;
}

/* controller.c: switches, command queue, pages, MIDI output, LEDs. */
void ctl_out(McController *mc, const uint8_t *bytes, unsigned length);
void ctl_log_midi(McController *mc, bool incoming, const uint8_t *bytes, unsigned length);
void ctl_cc_out(McController *mc, unsigned channel, unsigned number, unsigned value);
void ctl_set_toggle(McController *mc, unsigned channel, unsigned number, bool on);
void ctl_queue(McController *mc, unsigned command);
void ctl_action(McController *mc, unsigned index, McEvent event);
void ctl_select_scene(McController *mc, unsigned index);
void ctl_request_page(McController *mc, McValueOp op, unsigned value);
void ctl_disarm_keys(McController *mc);

/* controller_track.c: Time Engine tracks, loops, and MIDI clock. */
void ctl_remember_recording(McController *mc, const uint8_t *bytes, unsigned length);
void ctl_stop_track(McController *mc);
void ctl_requeue_loop(McController *mc);
bool ctl_write_take(McController *mc);
void ctl_track_action(McController *mc, McValueOp op, unsigned value);
void ctl_track_panic(McController *mc);
void ctl_play_track(McController *mc);
void ctl_capture_clock_pulse(McController *mc);
McPort ctl_clock_input(const McController *mc);
void ctl_local_tap(McController *mc, uint32_t elapsed_ms);

/* controller_live.c: switch and LED reports over USB for the editor's live mode. */
bool ctl_live_request(McController *mc, const uint8_t *bytes, unsigned length);
void ctl_live_poll(McController *mc);

/* controller_ramp.c: timed CC sweeps. */
void ctl_start_ramp(McController *mc, unsigned id);
void ctl_release_ramps(McController *mc, unsigned key);
void ctl_cancel_ramps(McController *mc);
void ctl_poll_ramps(McController *mc);

/* controller_thru.c: MIDI thru, and output that must not interrupt a long SysEx. */
bool ctl_is_sysex_fragment(const uint8_t *bytes, unsigned length);
void ctl_send(McController *mc, McPort port, const uint8_t *bytes, unsigned length);
void ctl_thru(McController *mc, McPort from, const uint8_t *bytes, unsigned length);
void ctl_thru_source_lost(McController *mc, McPort from);
void ctl_thru_panic(McController *mc);
void ctl_thru_poll(McController *mc);

/* controller_menu.c: menu, page picker, settings editor, encoder. */
void ctl_open_menu(McController *mc);
void ctl_picker_open(McController *mc);
void ctl_menu_switch(McController *mc, uint16_t key);
void ctl_menu_tap_hold(McController *mc, uint32_t duration);

/* controller_feedback.c: incoming MIDI, key feedback, host text, Kemper. */
void ctl_show_kemper(McController *mc);
void ctl_kemper_poll(McController *mc, uint32_t now);

/* controller_expression.c: expression pedals and pickup. */
void ctl_reset_expression(McController *mc, unsigned index);

#endif
