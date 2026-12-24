#ifndef CAPTAIN_CONTROLLER_H
#define CAPTAIN_CONTROLLER_H

#include "captain/config.h"
#include "captain/clock.h"
#include "captain/midi.h"
#include "captain/kemper.h"
#include "captain/track.h"

#define MC_QUEUE 64u
#define MC_TRACKS 99u

typedef enum { MC_MENU_PAGE_PICKER, MC_MENU_EXP_CALIBRATION, MC_MENU_JACK_1, MC_MENU_JACK_2, MC_MENU_USB_SETUP,
               MC_MENU_MIDI_CLOCK, MC_MENU_TAP_LED, MC_MENU_TRACK_START,
               MC_MENU_WIRELESS, MC_MENU_TRACK_TAKE, MC_MENU_COUNT } McMenuItem;
/* Each value is a field index in the saved settings record: append new settings, never reorder. */
typedef enum { MC_SETTING_CLOCK, MC_SETTING_TAP_LED, MC_SETTING_TRACK_START,
               MC_SETTING_WIRELESS, MC_SETTING_JACK_1, MC_SETTING_JACK_2, MC_SETTING_COUNT } McSetting;
/* Valid values of a setting are 0 up to this count. */
unsigned mc_setting_choices(McSetting setting);
typedef enum { MC_TAP_LED_DIM, MC_TAP_LED_OFF, MC_TAP_LED_MODE_COUNT } McTapLedMode;
typedef enum { MC_TRACK_START_IMMEDIATE, MC_TRACK_START_NEXT_BEAT, MC_TRACK_LOOP_1_BAR,
               MC_TRACK_LOOP_2_BARS, MC_TRACK_LOOP_4_BARS, MC_TRACK_START_MODE_COUNT } McTrackStart;
/* Switch modes come first so the default never drives a jack contact high. */
typedef enum { MC_JACK_SWITCH, MC_JACK_DUAL_SWITCH, MC_JACK_EXPRESSION, MC_JACK_EXPRESSION_REVERSED,
               MC_JACK_MODE_COUNT } McJackMode;
#define MC_JACKS 2u
typedef enum { MC_TRACK_IDLE, MC_TRACK_PLAYING, MC_TRACK_RECORDING, MC_TRACK_QUEUED, MC_TRACK_ARMED } McTrackState;

typedef struct {
    McClockMode clock_mode;
    McTapLedMode tap_led;
    McTrackStart track_start;
    bool wireless;
    McJackMode jacks[MC_JACKS];
} McSettings;

McSetting mc_menu_setting(McMenuItem item);
unsigned mc_setting_value(McSettings settings, McSetting setting);

#define MC_MIDI_LOG 5u

typedef struct {
    const McPage *page;
    unsigned page_index, program, bank;
    unsigned track, bpm, battery_mv, supply_mv;
    unsigned page_error_slot, page_error_line; /* Line 0: missing or unreadable file. */
    McTrackState track_state;
    uint32_t leds[MC_KEYS][3];
    char action[32], remote_name[32], host_text[32], tuner[12];
    char picker_name[32], midi_feedback[32];
    McMidiLogLine midi_log[MC_MIDI_LOG]; /* Oldest first; empty lines come last. */
    uint16_t held_keys;
    uint8_t expression_input, expression_value, picker_slot;
    McExpressionZone expression_cue;
    int8_t cents;
    McMenuItem menu_item;
    McMenuControls menu_controls;
    McSettings settings;
    unsigned setting_choice;
    bool has_program, tuner_active, page_error, setup_missing, picker_open, picker_valid;
    bool menu_open, calibration_open, setup_requested, setup_sync_failed;
    bool setting_open, setting_save_failed, radio_available, charging, no_expression, track_loop, track_fixed;
    bool jack_inputs;
    bool track_unsaved;
} McView;

unsigned mc_view_menu_count(const McView *view);
bool mc_view_menu_has_item(const McView *view, McMenuItem item);
unsigned mc_view_menu_position(const McView *view);
unsigned mc_view_menu_first_row(const McView *view, unsigned rows);
McPort mc_view_midi_port(const McView *view);

typedef struct {
    void *context;
    const char *identity; /* Model, version and install type, separated by semicolons. */
    uint16_t active_keys; /* Zero selects the full ten-switch layout. */
    McMenuControls menu_controls;
    uint16_t back_key; /* Encoder-menu back switch. Zero selects E. */
    bool radio_available, no_expression, jack_inputs;
    bool (*has_page)(void *context, unsigned page);
    bool (*load_page)(void *context, unsigned page, McPage *target);
    void (*remember_page)(void *context, unsigned page);
    bool (*save_setting)(void *context, McSetting setting, unsigned value);
    void (*midi)(void *context, McPort port, const uint8_t *bytes, unsigned length);
    /* Whether a SysEx fragment fits in the port's queue. NULL means it always does. */
    bool (*midi_room)(void *context, McPort port, unsigned length);
    void (*midi_panic)(void *context);
    void (*midi_diagnostics)(void *context, uint32_t counters[MC_MIDI_PLATFORM_COUNTERS]);
    bool (*hid)(void *context, McHidOp op, const uint8_t *data, unsigned length);
    void (*show)(void *context, const McView *view);
    bool (*has_track)(void *context, unsigned track);
    bool (*load_track)(void *context, unsigned number, McTrack *track);
    bool (*save_track)(void *context, unsigned number, const McTrack *track, uint32_t duration);
} McPlatform;

typedef struct {
    uint32_t raw_since, down_since, tap_at, released_at;
    uint8_t step, displayed_step, feedback_step;
    bool raw, stable, held, eligible, menu_press, triggered, rgb_override;
    bool double_pending; /* Released once, and waiting to see whether a second press follows. */
    bool pressed; /* Between a press action and its release, from the switch or external control. */
    uint8_t reported[MC_FEEDBACK_SOURCES]; /* Step each feedback source last showed, 0 for off. */
    uint32_t override[3];
} McKeyState;

typedef struct {
    char text[32];
    uint8_t used;
    bool high, selected, open;
} McHostText;

typedef struct {
    uint8_t source; /* Input port plus one, 0 when no long SysEx is passing to this output. */
    uint32_t at;
} McSysExStream;

typedef struct {
    McSysExStream streams[MC_PORTS]; /* By output port. */
    uint8_t held[256]; /* Port, length and bytes of messages waiting for a stream to end. */
    uint16_t held_used;
    uint32_t cut; /* Long SysEx cut short, and messages lost while one passed through. */
} McThru;

#define MC_LIVE_STATE 5u
/* What the Preset Editor's live mode last received. */
typedef struct {
    bool active, state_known;
    uint8_t state[MC_LIVE_STATE];
    uint16_t rings_known;
    uint32_t leds[MC_KEYS][3], renewed_at, reported_at;
} McLive;

#define MC_RAMPS 4u
typedef struct {
    uint16_t command; /* Index in the page's commands, 0 when the slot is free. */
    uint8_t owner, last;
    bool reversing;
    uint32_t position, updated_at, sent_at; /* Milliseconds along the ramp, and controller times. */
} McRamp;

typedef struct {
    McPlatform platform;
    McPage pages[2];
    McView view;
    McKeyState keys[MC_KEYS];
    McMidiParser midi_rx[MC_PORTS];
    McHostText host_text[MC_PORTS];
    McClock clock;
    McKemper kemper;
    int8_t key_effect[MC_KEYS];
    uint16_t gesture_toggle[MC_KEYS][2]; /* First [CCT] of the short and long gestures, 0 for none. */
    uint16_t pc_channels; /* Channels the page sends Program Change on. */
    McExpression expressions[2];
    uint8_t expression_position[2], last_exp[2], encoder_value, encoder_pressed;
    uint32_t encoder_down_at;
    bool encoder_consumed;
    uint8_t known_cc[16][128];
    McExpressionZone exp_zone[2], exp_cue[2];
    bool exp_acquired[2];
    bool encoder_toggle;
    uint16_t program[16];
    uint16_t pending_program; /* Preselected bank. Only valid with a pending channel. */
    uint8_t pending_channel;  /* 1-16, or 0 when no bank waits for an autoN press. */
    uint8_t cc[16][128];
    uint8_t toggle_on[16][128 / 8], toggle_known[16][128 / 8];
    uint16_t song_position;
    uint8_t song;
    int8_t selected[6];
    uint32_t now, resume_at, tap_at, track_started, track_queued_at, midi_feedback_at;
    uint32_t loop_started, loop_record_duration;
    uint32_t take_duration;
    unsigned loop_ticks;
    uint8_t loop_notes[16][16];
    uint16_t loop_sustain;
    bool dirty, delay_pending, tap_valid, command_midi;
    McRamp ramps[MC_RAMPS];
    McThru thru;
    McLive live;
    uint16_t jobs[MC_QUEUE];
    uint8_t read_job, write_job;
    uint8_t pending_page, page_slot;
    McTrack track;
    unsigned track_cursor, dropped_jobs;
} McController;

void mc_controller_init(McController *mc, McPlatform platform, unsigned page,
                        uint16_t held_keys, uint32_t now);
void mc_controller_poll(McController *mc, uint16_t keys, uint32_t now);
void mc_controller_clock_poll(McController *mc, uint32_t now_us);
void mc_controller_set_settings(McController *mc, McSettings settings);
void mc_controller_midi(McController *mc, McPort port, uint8_t byte);
void mc_controller_midi_reset(McController *mc, McPort port);
void mc_controller_notify_page(const McController *mc, McPort port);
void mc_controller_expression(McController *mc, unsigned index, unsigned value);
void mc_controller_expression_lost(McController *mc, unsigned index);
void mc_controller_encoder(McController *mc, int delta, bool pressed);
void mc_controller_toggle_menu(McController *mc);
void mc_controller_close_calibration(McController *mc, uint16_t keys, bool encoder_pressed);
void mc_controller_power(McController *mc, unsigned supply_mv, unsigned battery_mv, bool charging);

#endif
