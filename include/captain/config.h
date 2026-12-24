#ifndef CAPTAIN_CONFIG_H
#define CAPTAIN_CONFIG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MC_KEYS 10u
#define MC_STEPS 10u
#define MC_PAGES 100u
#define MC_COMMANDS 768u
#define MC_PAYLOAD 8192u
#define MC_LINE 2048u
#define MC_MIDI_MAX 64u
#define MC_NO_PAGE 255u

/* Switch order is 1–5 across the top and A–E across the bottom. */
enum { MC_KEY_1 = 1u << 0, MC_KEY_2 = 1u << 1, MC_KEY_3 = 1u << 2, MC_KEY_4 = 1u << 3,
       MC_KEY_5 = 1u << 4, MC_KEY_A = 1u << 5, MC_KEY_B = 1u << 6, MC_KEY_C = 1u << 7, MC_KEY_D = 1u << 8,
       MC_KEY_E = 1u << 9, MC_ALL_KEYS = (1u << MC_KEYS) - 1u };
typedef enum { MC_DOWN, MC_HOLD, MC_UP, MC_LONG_UP, MC_DOUBLE, MC_EVENTS } McEvent;
/* Scene groups stay last: MC_SELECT and above are scenes. */
typedef enum { MC_NORMAL, MC_TAP, MC_MOMENTARY, MC_MOMENTARY_INVERSE, MC_SELECT, MC_SELECT1, MC_SELECT2,
               MC_SELECT3, MC_SELECT4, MC_SELECT5 } McLightMode;
typedef enum {
    MC_CMD_MIDI, MC_CMD_PC, MC_CMD_CC, MC_CMD_TOGGLE, MC_CMD_PAGE, MC_CMD_TRACK,
    MC_CMD_HID, MC_CMD_WAIT, MC_CMD_SONG_POSITION, MC_CMD_SONG_SELECT, MC_CMD_EXP,
    MC_CMD_PAGE_PICKER, MC_CMD_MENU, MC_CMD_PANIC,
    MC_CMD_RAMP /* Value is the duration in ms, data holds the start and end values. */
} McOpcode;
/* What a ramp does when its switch is released. */
typedef enum { MC_RAMP_HOLD, MC_RAMP_RESET, MC_RAMP_REVERSE } McRampRelease;
typedef enum { MC_SET, MC_INC, MC_DEC, MC_BANK_INC, MC_BANK_DEC, MC_AUTO,
               MC_AUTO_TAP, MC_RESET, MC_PLAY, MC_STOP, MC_RECORD, MC_RECORD_LOOP } McValueOp;
typedef enum { MC_HID_SEND, MC_HID_PRESS, MC_HID_RELEASE, MC_HID_TEXT } McHidOp;
typedef enum { MC_DISPLAY_AUTO, MC_DISPLAY_PROGRAM, MC_DISPLAY_ACTION } McDisplayMode;
typedef enum { MC_THEME_CLASSIC, MC_THEME_AMBER } McDisplayTheme;
/* Encoder-only boards go back with a long encoder press. */
typedef enum { MC_MENU_ENCODER, MC_MENU_FOUR_SWITCH, MC_MENU_TAP_HOLD, MC_MENU_ENCODER_ONLY } McMenuControls;

/* Index zero is the end of a list. Payloads are owned by the current page. */
typedef struct { uint16_t first, last, name; } McList;
typedef struct {
    uint16_t next, data, value;
    uint8_t opcode, op, channel, number, size;
} McCommand;
typedef enum { MC_EXP_LINEAR, MC_EXP_SLOW, MC_EXP_FAST } McExpressionCurve;
typedef enum { MC_EXP_MIDDLE, MC_EXP_HEEL, MC_EXP_TOE } McExpressionZone;
typedef struct {
    uint8_t channel, cc, min, max;
    bool pickup;
    McExpressionCurve curve;
    McList heel, toe;
} McExpression;
typedef struct { uint8_t channel, cc, value; } McPageLoadCc;
/* CC first_cc + N loads page N. Channel 0 disables it. */
typedef struct { uint8_t channel, first_cc; } McPageSelectCc;
typedef struct {
    uint8_t status, number, off, on;
    uint8_t count, values[MC_STEPS]; /* UINT8_MAX skips a cycle step. */
} McKeyFeedback;
/* An extra on/off source. Source N of the switch shows ledcolorN while it is on. */
typedef struct { uint8_t status, number, off, on; } McFeedbackSource;
#define MC_FEEDBACK_SOURCES 4u
typedef enum { MC_ANIM_NONE, MC_ANIM_FLASH, MC_ANIM_SPIN } McAnimationMode;
#define MC_ANIM_DEFAULT_MS 500u
/* A zero period follows the beat. */
typedef struct { uint16_t mode : 2, period_ms : 14; } McAnimation;
typedef struct {
    McList events[MC_STEPS][MC_EVENTS];
    uint32_t colors[MC_STEPS + 1][3];
    McAnimation animations[MC_STEPS + 1];
    uint16_t color_set;
    uint8_t steps, light_mode;
    uint8_t reset_mode; /* Scene group (McLightMode) that resets this switch, 0 for none. */
    uint8_t led_gestures; /* Bit N set: LED N shows the long gesture's toggle instead of the short one's. */
    bool split_leds;
    bool host_light; /* Only incoming MIDI changes the ring and scene selection. */
    McKeyFeedback feedback;
    McFeedbackSource sources[MC_FEEDBACK_SOURCES - 1u];
} McKeyConfig;
typedef struct {
    char name[32];
    uint16_t double_ms; /* Longest gap between the two presses of a double press. */
    uint16_t long_ms, tap_min, tap_max, pc_open;
    uint8_t led_brightness, screen_brightness, low_light;
    uint8_t external_ch, encoder_ch, encoder_cc, encoder_toggle, display_text_ch;
    uint8_t group_size, pc_bank_select, bank_offset, display_group;
    uint8_t wireless_id, wireless_db;
    bool bank_preselect; /* bank_inc and bank_dec wait for an autoN press before sending. */
    bool din_through; /* DIN IN repeats on DIN OUT, on top of `through`. */
    bool through, external, dim_selection, battery_charge, kemper_player;
    bool display_midi_log; /* Recent MIDI in place of the large readout. */
    bool display_battery, display_expression, debug_power, encoder_press_midi;
    McDisplayMode display_mode;
    McDisplayTheme display_theme;
    McPageLoadCc page_load_cc;
    McPageSelectCc page_select_cc;
    McExpression expression[2];
    McList pc_groups[10];
    uint8_t cc_group[128];
    McKeyConfig keys[MC_KEYS];
    McCommand commands[MC_COMMANDS + 1];
    uint8_t payload[MC_PAYLOAD];
    uint16_t command_count, payload_used;
    unsigned error_line; /* First rejected line of the last parse, or 0. */
} McPage;
/* Highest program a page can send. Larger values are limited to it. */
unsigned mc_page_max_program(const McPage *page);

typedef struct { unsigned line, errors, unknown; char message[128]; } McParseReport;
/* A reader returns 0..255 per byte, -1 at EOF, or -2 on I/O failure. */
typedef int (*McReadByte)(void *context);
typedef enum {
    MC_PARSE_UNKNOWN_SETTING = 1, MC_PARSE_INVALID_SETTING, MC_PARSE_INVALID_COMMAND,
    MC_PARSE_CAPACITY, MC_PARSE_SECTION, MC_PARSE_ASSIGNMENT, MC_PARSE_LINE_LIMIT,
    MC_PARSE_NULL_BYTE, MC_PARSE_READ_ERROR
} McParseIssue;
/* One parsed line, or a page-level issue reported against a line. Pointers are valid
 * only during the callback. Target is the McList, McList.name or colour row the line
 * addresses, so tools can map source lines to the page without re-parsing them. */
typedef struct {
    unsigned line;
    McParseIssue issue;
    const char *setting;
    int section; /* -1 GlobalSetup, -2 ignored section, else key index. */
    bool header;
    const void *target;
} McParseLine;
typedef void (*McParseObserver)(void *context, const McParseLine *line);

void mc_page_defaults(McPage *page);
void mc_page_demo(McPage *page, unsigned number, uint16_t active_keys, McMenuControls controls);
bool mc_page_parse(McPage *page, McReadByte read, void *context,
                   McParseReport *report);
bool mc_page_parse_observed(McPage *page, McReadByte read, void *context,
                            McParseReport *report, McParseObserver observe);
unsigned mc_page_target(unsigned current, McValueOp op, unsigned value,
                        bool (*has_page)(void *context, unsigned page), void *context);
int mc_key_number(char label);

#endif
