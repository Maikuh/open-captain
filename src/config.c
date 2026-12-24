#include "captain/config.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

typedef struct { char *rest; bool bad; bool capacity; } Tokens;

static char *trim(char *text) {
    while (isspace((unsigned char)*text)) ++text;
    char *end = text + strlen(text);
    while (end > text && isspace((unsigned char)end[-1])) *--end = 0;
    return text;
}

static bool same(const char *left, const char *right) {
    while (*left && tolower((unsigned char)*left) == tolower((unsigned char)*right)) {
        ++left;
        ++right;
    }
    return !*left && !*right;
}

static char *next_token(Tokens *tokens) {
    char *start = trim(tokens->rest);
    if (!*start || *start == '#' || *start == ';' || !strncmp(start, "//", 2)) return NULL;
    char *end = *start == '[' ? strchr(start + 1, ']') : NULL;
    if (!end) {
        tokens->bad = true;
        return NULL;
    }
    *end = 0;
    tokens->rest = end + 1;
    return trim(start + 1);
}

static bool number(const char *text, unsigned max, unsigned *value) {
    if (!text || !isdigit((unsigned char)*text)) return false;
    const int base = text[0] == '0' && (text[1] == 'x' || text[1] == 'X') ? 16 : 10;
    char *end;
    const unsigned long candidate = strtoul(text, &end, base);
    if (*end || candidate > max) return false;
    *value = (unsigned)candidate;
    return true;
}

static bool decimal(const char *text, unsigned max, unsigned *value) {
    for (const char *c = text; c && *c; ++c) if (!isdigit((unsigned char)*c)) return false;
    return number(text, max, value);
}

static bool boolean(const char *text, bool *value) {
    if (same(text, "on") || same(text, "1")) *value = true;
    else if (same(text, "off") || same(text, "0")) *value = false;
    else return false;
    return true;
}

int mc_key_number(char label) {
    if (label >= '1' && label <= '5') return label - '1';
    label = (char)toupper((unsigned char)label);
    return label >= 'A' && label <= 'E' ? 5 + label - 'A' : -1;
}

unsigned mc_page_target(unsigned current, McValueOp op, unsigned value,
                        bool (*has_page)(void *context, unsigned page), void *context) {
    if (!has_page || current >= MC_PAGES || value >= MC_PAGES) return MC_NO_PAGE;
    if (op == MC_SET) return has_page(context, value) ? value : MC_NO_PAGE;
    const unsigned offset = op == MC_INC ? 1 : MC_PAGES - 1;
    unsigned page = current;
    for (unsigned i = 0; i < MC_PAGES - 1; ++i) {
        page = (page + offset) % MC_PAGES;
        if (has_page(context, page)) return page;
    }
    return MC_NO_PAGE;
}

void mc_page_defaults(McPage *page) {
    memset(page, 0, sizeof(*page));
    snprintf(page->name, sizeof(page->name), "MIDI");
    page->command_count = 1;
    page->payload_used = 1;
    page->long_ms = 1000;
    page->double_ms = 300;
    page->tap_min = 20;
    page->tap_max = 256;
    page->led_brightness = 45;
    page->screen_brightness = 80;
    page->display_expression = true;
    page->low_light = 10;
    page->external_ch = 16;
    page->encoder_ch = 1;
    page->encoder_cc = 43;
    page->encoder_toggle = 40;
    page->group_size = 5;
    page->pc_bank_select = 1;
    page->wireless_id = 8;
    page->wireless_db = 6;
    page->dim_selection = true;
    page->expression[0] = (McExpression){.channel = 1, .cc = 1, .max = 127};
    page->expression[1] = (McExpression){.channel = 1, .cc = 7, .max = 127};
    for (unsigned i = 0; i < MC_KEYS; ++i) page->keys[i].steps = 1;
}

unsigned mc_page_max_program(const McPage *page) {
    enum { KEMPER_MAX_RIG = 623 };
    if (page->kemper_player) return KEMPER_MAX_RIG;
    return (page->pc_bank_select ? page->pc_bank_select : 1u) * 128u - 1u;
}

static uint16_t save(McPage *page, const void *data, size_t size) {
    if (size > MC_PAYLOAD - page->payload_used) return 0;
    const uint16_t offset = page->payload_used;
    memcpy(page->payload + offset, data, size);
    page->payload_used += (uint16_t)size;
    return offset;
}

static bool append(McPage *page, McList *list, McCommand command) {
    if (page->command_count > MC_COMMANDS) return false;
    const uint16_t i = page->command_count++;
    page->commands[i] = command;
    if (list->last) page->commands[list->last].next = i;
    else list->first = i;
    list->last = i;
    return true;
}

static bool value_op(const char *text, unsigned max, McCommand *command) {
    unsigned value;
    if (!text) return false;
    if (number(text, max, &value)) command->value = (uint16_t)value;
    else if (same(text, "value_inc")) command->op = MC_INC;
    else if (same(text, "value_dec")) command->op = MC_DEC;
    else if (same(text, "bank_inc")) command->op = MC_BANK_INC;
    else if (same(text, "bank_dec")) command->op = MC_BANK_DEC;
    else if (same(text, "autotap")) command->op = MC_AUTO_TAP;
    else if (!strncasecmp(text, "auto", 4) && number(text + 4, 9, &value)) {
        command->op = MC_AUTO;
        command->value = (uint16_t)value;
    } else return false;
    return true;
}

static bool put_midi(McPage *page, Tokens *tokens, McCommand *command,
                     const uint8_t *bytes, unsigned size) {
    command->opcode = MC_CMD_MIDI;
    command->size = (uint8_t)size;
    command->data = save(page, bytes, size);
    if (!command->data) tokens->capacity = true;
    return command->data != 0;
}

static bool channel_command(McPage *page, Tokens *tokens, unsigned channel, McCommand *command) {
    const char *type = next_token(tokens);
    const char *first = next_token(tokens);
    const char *second = next_token(tokens);
    unsigned number_a, number_b;
    command->channel = (uint8_t)channel;
    if (!type || !first || !second) return false;
    if (same(type, "pc")) {
        command->opcode = MC_CMD_PC;
        return value_op(first, 16383, command) && command->op != MC_AUTO_TAP;
    }
    if (!number(first, 127, &number_a)) return false;
    command->number = (uint8_t)number_a;
    if (same(type, "cc") || same(type, "cct")) {
        command->opcode = same(type, "cc") ? MC_CMD_CC : MC_CMD_TOGGLE;
        return value_op(second, 127, command) &&
               (command->opcode != MC_CMD_TOGGLE || command->op == MC_SET);
    }
    if (same(type, "ccramp")) {
        unsigned start, end, duration;
        if (!number(second, 127, &start) || !number(next_token(tokens), 127, &end) ||
            !number(next_token(tokens), 60000, &duration) || duration < 10) return false;
        const char *mode = next_token(tokens);
        if (!mode) return false;
        if (same(mode, "hold")) command->op = MC_RAMP_HOLD;
        else if (same(mode, "reset")) command->op = MC_RAMP_RESET;
        else if (same(mode, "reverse")) command->op = MC_RAMP_REVERSE;
        else return false;
        const uint8_t range[] = {(uint8_t)start, (uint8_t)end};
        command->opcode = MC_CMD_RAMP;
        command->value = (uint16_t)duration;
        command->data = save(page, range, sizeof(range));
        if (!command->data) tokens->capacity = true;
        return command->data != 0;
    }
    if (!same(type, "nt") || !number(second, 127, &number_b)) return false;
    const uint8_t note[] = {(uint8_t)(0x90u | (channel - 1u)), (uint8_t)number_a, (uint8_t)number_b};
    return put_midi(page, tokens, command, note, sizeof(note));
}

typedef struct { const char *name; uint8_t value; } NamedByte;

static unsigned named_byte(const NamedByte *names, size_t count, const char *text) {
    for (size_t i = 0; i < count; ++i) if (same(text, names[i].name)) return names[i].value;
    return 0;
}
#define COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

static bool hid_command(McPage *page, Tokens *tokens, McCommand *command) {
    static const NamedByte modifiers[] = {
        {"ctrl", 1}, {"shift", 2}, {"alt", 4}, {"option", 4}, {"windows", 8}, {"command", 8}
    };
    static const NamedByte keys[] = {
        {"enter",40},{"esc",41},{"backspace",42},{"tab",43},{"space",44},{"minus",45},
        {"plus",46},{"home",74},{"page_up",75},{"delete",76},{"end",77},{"page_down",78},
        {"right",79},{"left",80},{"down",81},{"up",82},{"pn_/",84},{"pn_*",85},
        {"pn_-",86},{"pn_+",87},{"pn_enter",88},{"pn_0",98},{"pn_point",99}
    };
    static const NamedByte controls[] = {
        {"vol_up",0xe9},{"vol_down",0xea},{"play_pause",0xcd},{"stop",0xb7},
        {"prev_track",0xb6},{"next_track",0xb5}
    };
    const char *operation = next_token(tokens);
    if (!operation) return false;
    const char *args[12];
    unsigned count = 0;
    const char *token;
    while ((token = next_token(tokens)) && !same(token, "end")) {
        if (count == COUNT_OF(args)) return false;
        args[count++] = token;
    }
    if (!token || !count) return false;
    if (same(operation, "delay")) {
        unsigned delay;
        if (count != 1 || !number(args[0], 60000, &delay)) return false;
        command->opcode = MC_CMD_WAIT;
        command->value = (uint16_t)delay;
        return true;
    }
    command->opcode = MC_CMD_HID;
    if (same(operation, "send")) command->op = MC_HID_SEND;
    else if (same(operation, "press")) command->op = MC_HID_PRESS;
    else if (same(operation, "release")) command->op = MC_HID_RELEASE;
    else return false;
    uint8_t packet[10] = {0}; /* modifiers, mouse buttons, consumer usage, and six key usages */
    unsigned used = 0, letters = 0;
    char text[7] = {0};
    for (unsigned i = 0; i < count; ++i) {
        const char *arg = args[i];
        unsigned usage = named_byte(modifiers, COUNT_OF(modifiers), arg);
        if (usage) {
            packet[0] |= (uint8_t)usage;
            continue;
        }
        if (same(arg, "mouse_l") || same(arg, "mouse_r")) {
            packet[1] |= same(arg, "mouse_l") ? 1u : 2u;
            continue;
        }
        usage = named_byte(controls, COUNT_OF(controls), arg);
        if (usage) {
            if (packet[2]) return false;
            packet[2] = (uint8_t)usage;
            continue;
        }
        usage = named_byte(keys, COUNT_OF(keys), arg);
        const size_t length = strlen(arg);
        char digit = length == 1 ? arg[0] : '\0';
        if (length == 3 && arg[0] == '\'' && arg[2] == '\'') digit = arg[1];
        unsigned n;
        if (!usage && length == 1 && isalpha((unsigned char)*arg)) {
            if (letters < 6) text[letters++] = *arg;
            usage = 4u + (unsigned)(tolower((unsigned char)*arg) - 'a');
        } else if (!usage && digit >= '0' && digit <= '9') {
            /* USB HID places the main keyboard's 0 after 1-9. */
            usage = digit == '0' ? 0x27u : 0x1eu + (unsigned)(digit - '1');
        } else if (!usage && (arg[0] == 'f' || arg[0] == 'F') && decimal(arg + 1, 12, &n) && n) {
            usage = 57 + n;
        } else if (!usage && length == 4 && !strncasecmp(arg, "pn_", 3) &&
                   decimal(arg + 3, 9, &n) && n) {
            usage = 88 + n;
        }
        if (!usage || used == 6) return false;
        packet[3 + used++] = (uint8_t)usage;
        if (same(arg, "plus")) packet[0] |= 2u;
    }
    if (letters == count && command->op == MC_HID_SEND) {
        command->op = MC_HID_TEXT;
        command->data = save(page, text, count);
        command->size = (uint8_t)count;
    } else {
        command->data = save(page, packet, 9);
        command->size = 9;
    }
    if (!command->data) tokens->capacity = true;
    return command->data != 0;
}

static bool system_command(McCommand *command, const char *type, const char *argument) {
    const char *const names[] = {"songpp", "songppinc", "songppdec", "songppreset",
                                 "songselect", "songselectinc", "songselectdec"};
    const uint8_t ops[] = {MC_SET, MC_INC, MC_DEC, MC_RESET, MC_SET, MC_INC, MC_DEC};
    for (unsigned i = 0; i < COUNT_OF(names); ++i) {
        if (!same(type, names[i])) continue;
        command->opcode = i < 4 ? MC_CMD_SONG_POSITION : MC_CMD_SONG_SELECT;
        command->op = ops[i];
        unsigned value = 0;
        if (command->op == MC_SET && !number(argument, i < 4 ? 16383 : 127, &value)) return false;
        command->value = (uint16_t)value;
        return true;
    }
    return false;
}

static bool parse_command(McPage *page, Tokens *tokens, const char *type, McCommand *command) {
    static const NamedByte realtime[] = {
        {"start", 0xfa}, {"continue", 0xfb}, {"stop", 0xfc}, {"systemreset", 0xff},
        {"clock", 0xf8}, {"activesense", 0xfe}
    };
    unsigned value;
    if (number(type, 16, &value) && value) return channel_command(page, tokens, value, command);
    if (same(type, "hid")) return hid_command(page, tokens, command);
    if (same(type, "sysex")) {
        uint8_t bytes[MC_MIDI_MAX] = {0xf0};
        unsigned count = 1;
        const char *arg;
        while ((arg = next_token(tokens)) && !same(arg, "end")) {
            if (count >= sizeof(bytes) - 1 || !number(arg, 127, &value)) return false;
            bytes[count++] = (uint8_t)value;
        }
        if (!arg) return false;
        bytes[count++] = 0xf7;
        return put_midi(page, tokens, command, bytes, count);
    }
    if (same(type, "page_picker")) {
        command->opcode = MC_CMD_PAGE_PICKER;
        return true;
    }
    if (same(type, "menu")) {
        command->opcode = MC_CMD_MENU;
        return true;
    }
    if (same(type, "panic")) {
        command->opcode = MC_CMD_PANIC;
        return true;
    }
    const char *arg = next_token(tokens);
    if (!arg) return false;
    if (same(type, "preset") || same(type, "timeengine")) {
        command->opcode = same(type, "preset") ? MC_CMD_PAGE : MC_CMD_TRACK;
        if (command->opcode == MC_CMD_TRACK) {
            if (same(arg, "begin")) command->op = MC_PLAY;
            else if (same(arg, "stop")) command->op = MC_STOP;
            else if (same(arg, "record")) command->op = MC_RECORD;
            else if (same(arg, "record_loop")) command->op = MC_RECORD_LOOP;
            if (command->op) return true;
        }
        return value_op(arg, 99, command) && command->op <= MC_DEC;
    }
    if (same(type, "syscmn")) return system_command(command, arg, next_token(tokens));
    if (same(type, "realtime")) {
        const uint8_t byte = (uint8_t)named_byte(realtime, COUNT_OF(realtime), arg);
        return byte && put_midi(page, tokens, command, &byte, 1);
    }
    if (same(type, "expccchange")) {
        uint8_t data[4];
        if (!same(arg, "exp1") && !same(arg, "exp2")) return false;
        command->opcode = MC_CMD_EXP;
        command->number = same(arg, "exp1") ? 0 : 1;
        for (unsigned i = 0; i < COUNT_OF(data); ++i) {
            if (!number(next_token(tokens), i == 0 ? 16 : 127, &value) || (i == 0 && !value))
                return false;
            data[i] = (uint8_t)value;
        }
        command->data = save(page, data, sizeof(data));
        if (!command->data) tokens->capacity = true;
        return command->data != 0;
    }
    return false;
}

typedef enum { UNKNOWN, VALID, INVALID, INVALID_COMMAND, CAPACITY } Field;

static Field commands(McPage *page, McList *list, char *text) {
    Tokens tokens = {.rest = text};
    const char *type;
    while ((type = next_token(&tokens))) {
        McCommand command = {0};
        if (!parse_command(page, &tokens, type, &command))
            return tokens.capacity ? CAPACITY : INVALID_COMMAND;
        if (!append(page, list, command)) return CAPACITY;
    }
    return tokens.bad ? INVALID_COMMAND : VALID;
}

typedef struct { const char *name; size_t offset; unsigned max; } Setting;
#define PAGE_FIELD(field, max) {#field, offsetof(McPage, field), max}

static Field global_settings(McPage *page, const char *key, char *value, const void **target) {
    const bool expression = !strncmp(key, "exp", 3) && (key[3] == '1' || key[3] == '2') && key[4] == '_';
    McExpression *exp = expression ? &page->expression[key[3] - '1'] : NULL;
    McList *list = exp && same(key + 5, "heel") ? &exp->heel : exp && same(key + 5, "toe") ? &exp->toe : NULL;
    unsigned n;
    if (!list && !strncmp(key, "pc_group_", 9) && decimal(key + 9, 9, &n)) list = &page->pc_groups[n];
    if (list) {
        *target = list;
        return commands(page, list, value);
    }
    static const Setting integers[] = {
        {"ledbright", offsetof(McPage, led_brightness), 100},
        {"screenbright", offsetof(McPage, screen_brightness), 100},
        {"lowlightlevel", offsetof(McPage, low_light), 100},
        {"externalmidicontrolch", offsetof(McPage, external_ch), 16},
        {"encoderch", offsetof(McPage, encoder_ch), 16},
        {"encoderccnum", offsetof(McPage, encoder_cc), 127},
        {"encoderkeycctoggle", offsetof(McPage, encoder_toggle), 127},
        {"group_number", offsetof(McPage, group_size), 128},
        {"display_bank_offset", offsetof(McPage, bank_offset), 127},
        PAGE_FIELD(pc_bank_select, 10), PAGE_FIELD(wireless_id, 99), PAGE_FIELD(wireless_db, 14),
    };
    static const Setting switches[] = {
        {"externalmidicontrol", offsetof(McPage, external), 0},
        {"ledselectlowlight", offsetof(McPage, dim_selection), 0},
        {"pc_bank_preselect", offsetof(McPage, bank_preselect), 0},
        PAGE_FIELD(battery_charge, 0), PAGE_FIELD(kemper_player, 0),
        PAGE_FIELD(display_midi_log, 0), PAGE_FIELD(display_battery, 0), PAGE_FIELD(display_expression, 0), PAGE_FIELD(debug_power, 0)
    };
    Tokens tokens = {.rest = value};
    const char *first = next_token(&tokens);
    if (same(key, "page_load_cc")) {
        if (first && same(first, "off")) {
            if (next_token(&tokens) || tokens.bad) return INVALID;
            page->page_load_cc = (McPageLoadCc){0};
            return VALID;
        }
        unsigned channel, cc, amount;
        if (!number(first, 16, &channel) || !channel ||
            !number(next_token(&tokens), 127, &cc) || !number(next_token(&tokens), 127, &amount) ||
            next_token(&tokens) || tokens.bad) return INVALID;
        page->page_load_cc = (McPageLoadCc){channel, cc, amount};
        return VALID;
    }
    if (same(key, "page_select_cc")) {
        unsigned channel = 0, cc = 0;
        if (!first || (!same(first, "off") && (!number(first, 16, &channel) || !channel ||
                                               !number(next_token(&tokens), 127, &cc))) ||
            next_token(&tokens) || tokens.bad) return INVALID;
        page->page_select_cc = (McPageSelectCc){(uint8_t)channel, (uint8_t)cc};
        return VALID;
    }
    if (same(key, "cc_value_gropnumber") || same(key, "cc_value_groupnumber")) {
        while (first) {
            unsigned size;
            if (!number(first, 127, &n) || !number(next_token(&tokens), 128, &size) || !size)
                return INVALID;
            page->cc_group[n] = (uint8_t)size;
            first = next_token(&tokens);
        }
        return tokens.bad ? INVALID : VALID;
    }
    if (!first) return tokens.bad ? INVALID : UNKNOWN;
    for (unsigned i = 0; i < COUNT_OF(integers); ++i) {
        const Setting *field = &integers[i];
        if (!same(key, field->name)) continue;
        if (!number(first, field->max, &n) || (!n && (field->max == 16 || field->max == 128)))
            return INVALID;
        *((uint8_t *)page + field->offset) = (uint8_t)n;
        return VALID;
    }
    if (same(key, "midithrough")) {
        page->din_through = same(first, "all");
        if (!page->din_through) return boolean(first, &page->through) ? VALID : INVALID;
        page->through = true;
        return VALID;
    }
    for (unsigned i = 0; i < COUNT_OF(switches); ++i) {
        if (same(key, switches[i].name))
            return boolean(first, (bool *)((char *)page + switches[i].offset)) ? VALID : INVALID;
    }
    if (same(key, "wireless_2.4g")) {
        /* Stock pages pick the radio here; Open Captain keeps that choice in the menu. */
        bool ignored;
        return boolean(first, &ignored) ? VALID : INVALID;
    }
    if (same(key, "page_name")) {
        snprintf(page->name, sizeof(page->name), "%s", first);
        return VALID;
    }
    if (same(key, "encoder_press")) {
        if (same(first, "page_picker")) page->encoder_press_midi = false;
        else if (same(first, "midi")) page->encoder_press_midi = true;
        else return INVALID;
        return VALID;
    }
    if (same(key, "display_mode")) {
        if (same(first, "auto")) page->display_mode = MC_DISPLAY_AUTO;
        else if (same(first, "program")) page->display_mode = MC_DISPLAY_PROGRAM;
        else if (same(first, "action")) page->display_mode = MC_DISPLAY_ACTION;
        else return INVALID;
        return VALID;
    }
    if (same(key, "display_theme")) {
        if (same(first, "classic")) page->display_theme = MC_THEME_CLASSIC;
        else if (same(first, "amber")) page->display_theme = MC_THEME_AMBER;
        else return INVALID;
        return VALID;
    }
    if (same(key, "display_text_ch")) {
        if (!number(first, 16, &n)) return INVALID;
        page->display_text_ch = (uint8_t)n;
        return VALID;
    }
    if (same(key, "double_ms")) {
        if (!number(first, 1000, &n) || n < 100) return INVALID;
        page->double_ms = (uint16_t)n;
        return VALID;
    }
    if (same(key, "long_press_timing")) {
        const char *const seconds[] = {"1", "1.5", "2", "2.5", "3"};
        for (unsigned i = 0; i < COUNT_OF(seconds); ++i) {
            if (same(first, seconds[i])) {
                page->long_ms = (uint16_t)(1000u + 500u * i);
                return VALID;
            }
        }
        return INVALID;
    }
    const bool pc_open = same(key, "pc_open_num") || same(key, "pc_opennum");
    if (pc_open || same(key, "tapcountmin") || same(key, "tapcountmax")) {
        if (!number(first, 16383, &n)) return INVALID;
        if (pc_open) page->pc_open = (uint16_t)n;
        else if (same(key, "tapcountmin")) page->tap_min = (uint16_t)n;
        else page->tap_max = (uint16_t)n;
        return VALID;
    }
    if (same(key, "display_number_abc")) {
        const bool group = !strncasecmp(first, "abc", 3) && number(first + 3, 10, &n);
        page->display_group = group ? (uint8_t)n : 0;
        return group || !first[0] || same(first, "off") || same(first, "0") ? VALID : UNKNOWN;
    }
    if (exp) {
        const char *field = key + 5;
        if (same(field, "pickup")) return boolean(first, &exp->pickup) ? VALID : INVALID;
        if (same(field, "curve")) {
            if (same(first, "linear")) exp->curve = MC_EXP_LINEAR;
            else if (same(first, "slow")) exp->curve = MC_EXP_SLOW;
            else if (same(first, "fast")) exp->curve = MC_EXP_FAST;
            else return INVALID;
            return VALID;
        }
        if (same(field, "ch")) {
            if (!number(first, 16, &n) || !n) return INVALID;
            exp->channel = (uint8_t)n;
        } else {
            if (!number(first, 127, &n)) return INVALID;
            if (same(field, "cc")) exp->cc = (uint8_t)n;
            else if (same(field, "min")) exp->min = (uint8_t)n;
            else if (same(field, "max")) exp->max = (uint8_t)n;
            else return UNKNOWN;
        }
        return VALID;
    }
    return UNKNOWN;
}

static bool key_feedback(McKeyFeedback *target, const char *type, Tokens *tokens) {
    McKeyFeedback feedback = {0};
    if (!same(type, "off")) {
        const bool cc_steps = same(type, "ccsteps"), pc_steps = same(type, "pcsteps");
        const bool cc = cc_steps || same(type, "cc");
        unsigned channel, value;
        if ((!cc && !pc_steps && !same(type, "pc")) ||
            !number(next_token(tokens), 16, &channel) || !channel) return false;
        feedback.status = (uint8_t)((cc ? 0xb0u : 0xc0u) | (channel - 1u));
        if (!pc_steps) {
            if (!number(next_token(tokens), 127, &value)) return false;
            feedback.number = (uint8_t)value;
        }
        if (cc_steps || pc_steps) {
            bool mapped = false;
            const char *token;
            while ((token = next_token(tokens))) {
                if (feedback.count == MC_STEPS) return false;
                if (same(token, "-")) value = UINT8_MAX;
                else {
                    if (!number(token, 127, &value)) return false;
                    for (unsigned i = 0; i < feedback.count; ++i)
                        if (feedback.values[i] == value) return false;
                    mapped = true;
                }
                feedback.values[feedback.count++] = (uint8_t)value;
            }
            if (!mapped) return false;
        } else if (cc) {
            unsigned off, on;
            if (!number(next_token(tokens), 127, &off) ||
                !number(next_token(tokens), 127, &on) || off == on) return false;
            feedback.off = (uint8_t)off;
            feedback.on = (uint8_t)on;
        }
    }
    if (next_token(tokens) || tokens->bad) return false;
    *target = feedback;
    return true;
}

static bool key_animation(McAnimation *target, const char *mode, Tokens *tokens) {
    enum { MIN_PERIOD_MS = 100, MAX_PERIOD_MS = 5000 };
    static const NamedByte modes[] = {{"flash", MC_ANIM_FLASH}, {"spin", MC_ANIM_SPIN}};
    McAnimation animation = {.mode = named_byte(modes, COUNT_OF(modes), mode) & 3u};
    if (!animation.mode && !same(mode, "off")) return false;
    unsigned period = MC_ANIM_DEFAULT_MS;
    const char *speed = animation.mode ? next_token(tokens) : NULL;
    if (speed && same(speed, "beat")) period = 0;
    else if (speed && (!number(speed, MAX_PERIOD_MS, &period) || period < MIN_PERIOD_MS)) return false;
    if (next_token(tokens) || tokens->bad) return false;
    animation.period_ms = period & 0x3fffu;
    *target = animation;
    return true;
}

static bool light_mode(const char *text, uint8_t *mode) {
    static const char *const modes[] = {
        "normal", "tap", "momentary", "momentary_inverse",
        "select", "select1", "select2", "select3", "select4", "select5"
    };
    for (unsigned i = 0; i < COUNT_OF(modes); ++i) {
        if (!same(text, modes[i])) continue;
        *mode = (uint8_t)i;
        return true;
    }
    return false;
}

static Field key_settings(McPage *page, McKeyConfig *key, const char *name, char *value,
                          const void **target) {
    static const char *const prefixes[] = {"short_dw", "long", "short_up", "long_up", "double"};
    Tokens tokens = {.rest = value};
    unsigned n;
    for (unsigned i = 0; i < MC_EVENTS; ++i) {
        const size_t len = strlen(prefixes[i]);
        if (strncmp(name, prefixes[i], len) || !isdigit((unsigned char)name[len])) continue;
        char *tail;
        const long step = strtol(name + len, &tail, 10);
        if (step < 1 || step > (long)MC_STEPS) return INVALID;
        McList *list = &key->events[step - 1][i];
        if (!*tail) {
            *target = list;
            return commands(page, list, value);
        }
        if (strcmp(tail, "_name")) return UNKNOWN;
        *target = &list->name;
        const char *label = next_token(&tokens);
        if (!label) return tokens.bad ? INVALID : VALID;
        list->name = save(page, label, strlen(label) + 1);
        return list->name ? VALID : CAPACITY;
    }
    const char *first = next_token(&tokens);
    if (!first) return tokens.bad ? INVALID : UNKNOWN;
    if (same(name, "feedback")) return key_feedback(&key->feedback, first, &tokens) ? VALID : INVALID;
    if (!strncmp(name, "feedback", 8) && decimal(name + 8, MC_FEEDBACK_SOURCES, &n) && n >= 2) {
        McKeyFeedback feedback;
        if (!key_feedback(&feedback, first, &tokens) || feedback.count) return INVALID;
        key->sources[n - 2u] = (McFeedbackSource){feedback.status, feedback.number, feedback.off, feedback.on};
        return VALID;
    }
    if (same(name, "keytimes")) {
        if (!number(first, MC_STEPS, &n) || !n) return INVALID;
        key->steps = (uint8_t)n;
        return VALID;
    }
    if (same(name, "ledgesture")) {
        uint8_t long_leds = 0;
        const bool split = !same(first, "off");
        for (unsigned led = 0; split && led < 3; ++led) {
            if (!first || (!same(first, "short") && !same(first, "long"))) return INVALID;
            if (same(first, "long")) long_leds |= (uint8_t)(1u << led);
            first = next_token(&tokens);
        }
        if ((split && first) || next_token(&tokens) || tokens.bad) return INVALID;
        key->split_leds = split;
        key->led_gestures = long_leds;
        return VALID;
    }
    if (same(name, "ledcontrol")) {
        key->host_light = same(first, "host");
        return key->host_light || same(first, "local") ? VALID : INVALID;
    }
    if (same(name, "ledmode")) return light_mode(first, &key->light_mode) ? VALID : INVALID;
    if (same(name, "ledreset")) {
        uint8_t mode = 0;
        if (!same(first, "off") && (!light_mode(first, &mode) || mode < MC_SELECT)) return INVALID;
        key->reset_mode = mode;
        return VALID;
    }
    if (!strncmp(name, "ledanim", 7) && decimal(name + 7, MC_STEPS, &n))
        return key_animation(&key->animations[n], first, &tokens) ? VALID : INVALID;
    if (!strncmp(name, "ledcolor", 8) && decimal(name + 8, MC_STEPS, &n)) {
        unsigned color;
        *target = key->colors[n];
        if (!strncmp(first, "0x0x", 4)) first += 2;
        if (!number(first, 0xffffff, &color)) return INVALID;
        for (unsigned i = 0; i < 3; ++i) {
            const char *token = i ? next_token(&tokens) : NULL;
            if (token && !strncmp(token, "0x0x", 4)) token += 2;
            if (token && !number(token, 0xffffff, &color)) return INVALID;
            key->colors[n][i] = color;
        }
        key->color_set |= (uint16_t)(1u << n);
        return next_token(&tokens) || tokens.bad ? INVALID : VALID;
    }
    return UNKNOWN;
}

static McParseIssue parse_line(McPage *page, char *line, int *section,
                               unsigned line_number, McParseLine *parsed) {
    if (line_number == 1 && !strncmp(line, "\xef\xbb\xbf", 3)) line += 3;
    line = trim(line);
    if (!*line || *line == '#' || *line == ';' || !strncmp(line, "//", 2)) return 0;
    if (*line == '[') {
        char *end = strchr(line + 1, ']');
        if (!end) return MC_PARSE_SECTION;
        *end = 0;
        parsed->header = true;
        *section = -2;
        if (same(line + 1, "globalsetup")) *section = -1;
        else if (end - line == 5 && !strncasecmp(line + 1, "key", 3)) {
            *section = mc_key_number(line[4]);
            if (*section < 0) *section = -2;
        }
        return 0;
    }
    char *equal = strchr(line, '=');
    if (!equal) return MC_PARSE_ASSIGNMENT;
    *equal = 0;
    char *key = trim(line);
    for (char *p = key; *p; ++p) *p = (char)tolower((unsigned char)*p);
    Field result = UNKNOWN;
    if (*section == -1) result = global_settings(page, key, equal + 1, &parsed->target);
    else if (*section >= 0)
        result = key_settings(page, &page->keys[*section], key, equal + 1, &parsed->target);
    parsed->setting = key;
    switch (result) {
        case UNKNOWN: return MC_PARSE_UNKNOWN_SETTING;
        case INVALID: return MC_PARSE_INVALID_SETTING;
        case INVALID_COMMAND: return MC_PARSE_INVALID_COMMAND;
        case CAPACITY: return MC_PARSE_CAPACITY;
        case VALID: return 0;
    }
    return 0;
}

static void report_issue(McParseObserver observe, void *context, unsigned line, McParseIssue issue,
                         const char *setting, int section) {
    if (!observe) return;
    const McParseLine parsed = {.line = line, .issue = issue, .setting = setting, .section = section};
    observe(context, &parsed);
}

bool mc_page_parse_observed(McPage *page, McReadByte read, void *context,
                            McParseReport *report, McParseObserver observe) {
    /* Firmware callers run on a 4 KiB stack. */
    static char line[MC_LINE];
    size_t size = 0;
    int section = -1, c;
    McParseIssue line_issue = 0;
    unsigned feedback_lines[MC_KEYS] = {0}, tap_line = 0;
    memset(report, 0, sizeof(*report));
    page->error_line = 0;
    do {
        c = read(context);
        if (c == -2) {
            if (!report->errors) page->error_line = report->line + 1u;
            ++report->errors;
            if (!report->message[0]) snprintf(report->message, sizeof(report->message), "Input read failed");
            report_issue(observe, context, report->line + 1, MC_PARSE_READ_ERROR, NULL, section);
            break;
        }
        if (c >= 0 && c != '\n') {
            if (!c) line_issue = MC_PARSE_NULL_BYTE;
            else if (size + 1 >= sizeof(line)) {
                if (!line_issue) line_issue = MC_PARSE_LINE_LIMIT;
            }
            else line[size++] = (char)c;
            continue;
        }
        if (c == -1 && !size && !line_issue) break;
        ++report->line;
        line[size] = 0;
        McParseLine parsed = {.line = report->line};
        if (!line_issue) line_issue = parse_line(page, line, &section, report->line, &parsed);
        const char *setting = parsed.setting;
        if (!line_issue && section >= 0 && setting && same(setting, "feedback"))
            feedback_lines[section] = report->line;
        if (!line_issue && setting && (same(setting, "tapcountmin") || same(setting, "tapcountmax")))
            tap_line = report->line;
        if (line_issue == MC_PARSE_UNKNOWN_SETTING) ++report->unknown;
        else if (line_issue) {
            if (!report->errors) {
                snprintf(report->message, sizeof(report->message), "Line %u: invalid setting or capacity exceeded",
                         report->line);
                page->error_line = report->line;
            }
            ++report->errors;
        }
        if (observe && (line_issue || setting || parsed.header)) {
            parsed.issue = line_issue;
            parsed.section = section;
            observe(context, &parsed);
        }
        size = 0;
        line_issue = 0;
    } while (c >= 0);
    for (unsigned i = 0; i < MC_KEYS; ++i) {
        const McKeyConfig *key = &page->keys[i];
        if (key->feedback.count <= key->steps) continue;
        if (!report->errors) {
            snprintf(report->message, sizeof(report->message), "Line %u: feedback exceeds keytimes", feedback_lines[i]);
            page->error_line = feedback_lines[i];
        }
        ++report->errors;
        report_issue(observe, context, feedback_lines[i], MC_PARSE_INVALID_SETTING, "feedback", (int)i);
    }
    if (tap_line && page->tap_min >= page->tap_max) {
        if (!report->errors) {
            snprintf(report->message, sizeof(report->message), "Line %u: tapcountMIN must be below tapcountMAX", tap_line);
            page->error_line = tap_line;
        }
        ++report->errors;
        report_issue(observe, context, tap_line, MC_PARSE_INVALID_SETTING, "tapcountmax", -1);
    }
    return !report->errors;
}

bool mc_page_parse(McPage *page, McReadByte read, void *context, McParseReport *report) {
    return mc_page_parse_observed(page, read, context, report, NULL);
}

void mc_page_demo(McPage *page, unsigned number, uint16_t active_keys, McMenuControls controls) {
    mc_page_defaults(page);
    page->external = true;
    page->screen_brightness = 70;
    snprintf(page->name, sizeof(page->name), "%s", number ? "Effects" : "Programs");
    const uint16_t menu_key = controls == MC_MENU_TAP_HOLD ? MC_KEY_1 : MC_KEY_B;
    for (unsigned i = 0; i < MC_KEYS; ++i) {
        if (!(active_keys & (1u << i))) continue;
        McKeyConfig *key = &page->keys[i];
        const bool nav = controls == MC_MENU_ENCODER && (i == 4 || i == 9);
        McCommand command = {.channel = 1, .number = (uint8_t)(40u + i), .value = (uint16_t)i};
        command.opcode = number ? MC_CMD_TOGGLE : MC_CMD_PC;
        if (number) command.value = 127;
        if (nav) command = (McCommand){.opcode = MC_CMD_PAGE, .op = i == 4 ? MC_INC : MC_DEC};
        else if (!number) key->light_mode = MC_SELECT;
        const uint32_t color = nav ? 0xcccccc : number ? 0x20d980 : 0x287bff;
        for (unsigned led = 0; led < 3; ++led) {
            key->colors[0][led] = color;
            key->colors[1][led] = color;
        }
        key->color_set = 3;
        McList *action = &key->events[0][MC_UP];
        char label[16];
        if (nav) snprintf(label, sizeof(label), "%s page", i == 4 ? "Next" : "Previous");
        else snprintf(label, sizeof(label), number ? "Effect %u" : "Program %u", i);
        action->name = save(page, label, strlen(label) + 1u);
        append(page, action, command);
        if (controls != MC_MENU_ENCODER && (1u << i) == menu_key) {
            append(page, &key->events[0][MC_HOLD], (McCommand){.opcode = MC_CMD_MENU});
        }
    }
}
