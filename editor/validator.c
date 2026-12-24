#include "captain/config.h"
#include "captain/controller.h"

#include <stdio.h>
#include <string.h>

enum { INPUT_CAPACITY = 512 * 1024 };
static uint8_t input[INPUT_CAPACITY];
static uint8_t slots[MC_PAGES];
/* Separate from `input`, which a simulated page load overwrites. */
static uint8_t midi_input[MC_MIDI_MAX];
static McPage page;

typedef struct { size_t offset, length; } Input;

__attribute__((import_module("editor"), import_name("diagnostic")))
void editor_diagnostic(unsigned line, McParseIssue issue, const char *setting, size_t length);
__attribute__((import_module("editor"), import_name("model_line")))
void editor_model_line(unsigned line, int section, const char *setting, size_t length, unsigned kind,
                       unsigned owner, unsigned step, unsigned event);
__attribute__((import_module("editor"), import_name("model_setting")))
void editor_model_setting(const char *name, size_t name_length, const char *value, size_t value_length);
__attribute__((import_module("editor"), import_name("model_key")))
void editor_model_key(unsigned key, unsigned steps, unsigned light_mode, unsigned feedback_status,
                      unsigned feedback_number, unsigned feedback_off, unsigned feedback_on,
                      unsigned feedback_count, const uint8_t *feedback_values);
__attribute__((import_module("editor"), import_name("model_event")))
void editor_model_event(unsigned key, unsigned step, unsigned event, bool program, const char *name,
                        size_t length);
__attribute__((import_module("editor"), import_name("page_link")))
void editor_page_link(unsigned key, unsigned step, unsigned event,
                      unsigned target, unsigned missing);

/* A switch setting in the bracketed form the parser accepts. Only settings away from their default are sent. */
__attribute__((import_module("editor"), import_name("model_key_setting")))
void editor_model_key_setting(unsigned key, const char *name, size_t name_length, const char *value, size_t value_length);

static int read_byte(void *context) {
    Input *reader = context;
    return reader->offset < reader->length ? input[reader->offset++] : -1;
}

/* An editor-only warning that follows the parser's McParseIssue codes. */
enum { PROGRAM_RANGE = MC_PARSE_READ_ERROR + 1 };

static unsigned command_lines[MC_COMMANDS + 1], located_commands;

static void diagnostic(void *context, const McParseLine *line) {
    (void)context;
    while (located_commands < page.command_count) command_lines[located_commands++] = line->line;
    if (line->issue) editor_diagnostic(line->line, line->issue, line->setting,
                                       line->setting ? strlen(line->setting) : 0);
}

/* The limit depends on settings that may follow the command, so this runs on the whole page. */
static void check_program_range(void) {
    for (unsigned i = 1; i < page.command_count; ++i) {
        const McCommand *command = &page.commands[i];
        if (command->opcode == MC_CMD_PC && command->op == MC_SET && command->value > mc_page_max_program(&page))
            editor_diagnostic(command_lines[i], (McParseIssue)PROGRAM_RANGE, NULL, 0);
    }
}

__attribute__((export_name("input_address")))
uint8_t *input_address(void) { return input; }

__attribute__((export_name("input_capacity")))
size_t input_capacity(void) { return sizeof(input); }

__attribute__((export_name("midi_address")))
uint8_t *midi_address(void) { return midi_input; }

__attribute__((export_name("slots_address")))
uint8_t *slots_address(void) { return slots; }

static bool has_page(void *context, unsigned slot) {
    (void)context;
    return slots[slot] != 0;
}

__attribute__((export_name("check_page_links")))
void check_page_links(unsigned current) {
    for (unsigned key = 0; key < MC_KEYS; ++key) {
        for (unsigned step = 0; step < page.keys[key].steps; ++step) {
            for (unsigned event = 0; event < MC_EVENTS; ++event) {
                unsigned target = current;
                bool navigation = false;
                const McList *list = &page.keys[key].events[step][event];
                for (unsigned i = list->first; i; i = page.commands[i].next) {
                    const McCommand *command = &page.commands[i];
                    if (command->opcode != MC_CMD_PAGE) continue;
                    const unsigned next = mc_page_target(target, command->op, command->value,
                                                         has_page, NULL);
                    if (next == MC_NO_PAGE) {
                        const unsigned missing = command->op == MC_SET ? command->value : MC_NO_PAGE;
                        editor_page_link(key, step + 1, event, MC_NO_PAGE, missing);
                    } else {
                        navigation = true;
                        target = next;
                    }
                }
                if (navigation) editor_page_link(key, step + 1, event, target, MC_NO_PAGE);
            }
        }
    }
}

__attribute__((export_name("validate_page")))
bool validate_page(size_t length) {
    if (length > sizeof(input)) return false;
    Input reader = {0, length};
    McParseReport report;
    mc_page_defaults(&page);
    located_commands = page.command_count;
    const bool accepted = mc_page_parse_observed(&page, read_byte, &reader, &report, diagnostic);
    check_program_range();
    return accepted;
}

/* Kinds of storage a source line feeds, as reported to the editor's page model. */
enum { LINE_OTHER, LINE_COMMANDS, LINE_NAME, LINE_COLOR, LINE_EXPRESSION, LINE_PC_GROUP };

static unsigned modeled_line;

static void model_line(void *context, const McParseLine *line) {
    (void)context;
    /* Page-level checks repeat lines already reported. */
    if (line->line <= modeled_line) return;
    modeled_line = line->line;
    if (line->issue == MC_PARSE_NULL_BYTE || line->issue == MC_PARSE_LINE_LIMIT ||
        line->issue == MC_PARSE_READ_ERROR || (!line->setting && !line->header)) return;
    const uint8_t *target = line->target;
    unsigned kind = LINE_OTHER, owner = 0, step = 0, event = 0;
    for (unsigned key = 0; target && key < MC_KEYS && !kind; ++key) {
        McKeyConfig *config = &page.keys[key];
        for (unsigned s = 0; s < MC_STEPS && !kind; ++s) {
            for (unsigned e = 0; e < MC_EVENTS; ++e) {
                const McList *list = &config->events[s][e];
                if (target != (const uint8_t *)list && target != (const uint8_t *)&list->name) continue;
                kind = target == (const uint8_t *)list ? LINE_COMMANDS : LINE_NAME;
                owner = key, step = s + 1, event = e;
                break;
            }
        }
        for (unsigned n = 0; n <= MC_STEPS && !kind; ++n) {
            if (target == (const uint8_t *)config->colors[n]) kind = LINE_COLOR, owner = key, step = n;
        }
    }
    for (unsigned i = 0; target && i < 2 && !kind; ++i) {
        if (target == (const uint8_t *)&page.expression[i].heel) kind = LINE_EXPRESSION, owner = i;
        if (target == (const uint8_t *)&page.expression[i].toe) kind = LINE_EXPRESSION, owner = i, event = 1;
    }
    for (unsigned i = 0; target && i < 10 && !kind; ++i) {
        if (target == (const uint8_t *)&page.pc_groups[i]) kind = LINE_PC_GROUP, owner = i;
    }
    editor_model_line(line->line, line->section, line->setting, line->setting ? strlen(line->setting) : 0,
                      kind, owner, step, event);
}

static void setting_text(const char *name, const char *value) {
    editor_model_setting(name, strlen(name), value, strlen(value));
}

static void setting_number(const char *name, unsigned value) {
    char text[12];
    snprintf(text, sizeof(text), "%u", value);
    setting_text(name, text);
}

static void setting_switch(const char *name, bool value) {
    setting_text(name, value ? "on" : "off");
}

static void model_settings(void) {
    static const char *const modes[] = {"auto", "program", "action"};
    static const char *const curves[] = {"linear", "slow", "fast"};
    static const char *const timings[] = {"1", "1.5", "2", "2.5", "3"};
    setting_text("page_name", page.name);
    setting_text("display_mode", modes[page.display_mode]);
    setting_text("display_theme", page.display_theme == MC_THEME_AMBER ? "amber" : "classic");
    setting_text("encoder_press", page.encoder_press_midi ? "midi" : "page_picker");
    setting_text("long_press_timing", timings[(page.long_ms - 1000u) / 500u]);
    char text[24];
    if (page.display_group) snprintf(text, sizeof(text), "abc%u", page.display_group);
    else snprintf(text, sizeof(text), "off");
    setting_text("display_number_abc", text);
    if (page.page_load_cc.channel) {
        snprintf(text, sizeof(text), "[%u][%u][%u]", page.page_load_cc.channel, page.page_load_cc.cc,
                 page.page_load_cc.value);
    } else snprintf(text, sizeof(text), "[off]");
    setting_text("page_load_cc", text);
    if (page.page_select_cc.channel)
        snprintf(text, sizeof(text), "[%u][%u]", page.page_select_cc.channel, page.page_select_cc.first_cc);
    else snprintf(text, sizeof(text), "[off]");
    setting_text("page_select_cc", text);
    setting_text("midithrough", page.din_through ? "all" : page.through ? "on" : "off");
    const struct { const char *name; unsigned value; } numbers[] = {
        {"ledbright", page.led_brightness}, {"screenbright", page.screen_brightness},
        {"lowlightlevel", page.low_light}, {"externalmidicontrolch", page.external_ch},
        {"encoderch", page.encoder_ch}, {"encoderccnum", page.encoder_cc},
        {"encoderkeycctoggle", page.encoder_toggle}, {"group_number", page.group_size},
        {"display_bank_offset", page.bank_offset}, {"pc_bank_select", page.pc_bank_select},
        {"wireless_id", page.wireless_id}, {"wireless_db", page.wireless_db},
        {"display_text_ch", page.display_text_ch}, {"pc_open_num", page.pc_open},
        {"double_ms", page.double_ms}, {"tapcountmin", page.tap_min}, {"tapcountmax", page.tap_max},
    };
    for (size_t i = 0; i < sizeof(numbers) / sizeof(numbers[0]); ++i) setting_number(numbers[i].name, numbers[i].value);
    const struct { const char *name; bool value; } switches[] = {
        {"externalmidicontrol", page.external},
        {"ledselectlowlight", page.dim_selection},
        {"pc_bank_preselect", page.bank_preselect}, {"battery_charge", page.battery_charge}, {"kemper_player", page.kemper_player},
        {"display_midi_log", page.display_midi_log}, {"display_battery", page.display_battery}, {"display_expression", page.display_expression},
        {"debug_power", page.debug_power},
    };
    for (size_t i = 0; i < sizeof(switches) / sizeof(switches[0]); ++i) setting_switch(switches[i].name, switches[i].value);
    for (unsigned i = 0; i < 2; ++i) {
        const McExpression *exp = &page.expression[i];
        char name[16];
        const char *const fields[] = {"ch", "cc", "min", "max"};
        const unsigned values[] = {exp->channel, exp->cc, exp->min, exp->max};
        for (unsigned f = 0; f < 4; ++f) {
            snprintf(name, sizeof(name), "exp%u_%s", i + 1, fields[f]);
            setting_number(name, values[f]);
        }
        snprintf(name, sizeof(name), "exp%u_curve", i + 1);
        setting_text(name, curves[exp->curve]);
        snprintf(name, sizeof(name), "exp%u_pickup", i + 1);
        setting_switch(name, exp->pickup);
    }
}

static void key_setting(unsigned key, const char *name, const char *value) {
    editor_model_key_setting(key, name, strlen(name), value, strlen(value));
}

static void model_animations(unsigned key) {
    for (unsigned step = 0; step <= MC_STEPS; ++step) {
        const McAnimation animation = page.keys[key].animations[step];
        if (animation.mode == MC_ANIM_NONE) continue;
        const char *const mode = animation.mode == MC_ANIM_SPIN ? "spin" : "flash";
        char name[12], value[20];
        snprintf(name, sizeof(name), "ledanim%u", step);
        if (animation.period_ms) snprintf(value, sizeof(value), "[%s][%u]", mode, (unsigned)animation.period_ms);
        else snprintf(value, sizeof(value), "[%s][beat]", mode);
        key_setting(key, name, value);
    }
}

static void model_key_settings(unsigned key) {
    const McKeyConfig *config = &page.keys[key];
    model_animations(key);
    for (unsigned i = 0; i < MC_FEEDBACK_SOURCES - 1u; ++i) {
        const McFeedbackSource *source = &config->sources[i];
        if (!source->status) continue;
        const unsigned channel = (source->status & 0x0fu) + 1u;
        char name[12], value[32];
        snprintf(name, sizeof(name), "feedback%u", i + 2u);
        if ((source->status & 0xf0u) == 0xb0u)
            snprintf(value, sizeof(value), "[cc][%u][%u][%u][%u]", channel, source->number, source->off, source->on);
        else snprintf(value, sizeof(value), "[pc][%u][%u]", channel, source->number);
        key_setting(key, name, value);
    }
    if (config->reset_mode) {
        char value[12] = "[select]";
        if (config->reset_mode > MC_SELECT)
            snprintf(value, sizeof(value), "[select%u]", (config->reset_mode - MC_SELECT) % 10u);
        key_setting(key, "ledreset", value);
    }
    if (config->split_leds) {
        char value[24] = "";
        for (unsigned led = 0; led < 3; ++led)
            strcat(value, config->led_gestures & (1u << led) ? "[long]" : "[short]");
        key_setting(key, "ledgesture", value);
    }
    if (config->host_light) key_setting(key, "ledcontrol", "[host]");
}

static void model_keys(void) {
    for (unsigned key = 0; key < MC_KEYS; ++key) {
        const McKeyConfig *config = &page.keys[key];
        const McKeyFeedback *feedback = &config->feedback;
        editor_model_key(key, config->steps, config->light_mode, feedback->status, feedback->number,
                         feedback->off, feedback->on, feedback->count, feedback->values);
        model_key_settings(key);
        for (unsigned step = 0; step < MC_STEPS; ++step) {
            for (unsigned event = 0; event < MC_EVENTS; ++event) {
                const McList *list = &config->events[step][event];
                if (!list->first && !list->name) continue;
                bool program = false;
                for (unsigned i = list->first; i && !program; i = page.commands[i].next)
                    program = page.commands[i].opcode == MC_CMD_PC;
                const char *label = list->name ? (const char *)page.payload + list->name : NULL;
                editor_model_event(key, step + 1, event, program, label, label ? strlen(label) : 0);
            }
        }
    }
}

/* Reports the firmware's reading of a page: which lines feed which settings, and the
 * effective values. The editor renders from this instead of re-parsing the text. */
__attribute__((export_name("read_page")))
bool read_page(size_t length) {
    if (length > sizeof(input)) return false;
    Input reader = {0, length};
    McParseReport report;
    mc_page_defaults(&page);
    modeled_line = 0;
    const bool valid = mc_page_parse_observed(&page, read_byte, &reader, &report, model_line);
    model_settings();
    model_keys();
    return valid;
}

static McController simulator;
static uint16_t simulated_keys;

__attribute__((import_module("editor"), import_name("simulation_page")))
size_t editor_simulation_page(unsigned slot);
__attribute__((import_module("editor"), import_name("simulation_has_page")))
bool editor_simulation_has_page(unsigned slot);
__attribute__((import_module("editor"), import_name("simulation_midi")))
void editor_simulation_midi(McPort port, const uint8_t *bytes, unsigned length);
__attribute__((import_module("editor"), import_name("simulation_view")))
void editor_simulation_view(unsigned slot, const char *name, bool program_mode, unsigned program,
                            const char *action, const char *midi, const uint32_t *leds, unsigned held,
                            unsigned bpm, bool menu, bool page_error, unsigned group, unsigned offset,
                            McDisplayTheme theme);

static bool simulation_load(void *context, unsigned slot, McPage *target) {
    (void)context;
    const size_t length = editor_simulation_page(slot);
    if (length > sizeof(input)) return false;
    Input reader = {0, length};
    McParseReport report;
    mc_page_defaults(target);
    return mc_page_parse(target, read_byte, &reader, &report);
}

static bool simulation_exists(void *context, unsigned slot) {
    (void)context;
    return editor_simulation_has_page(slot);
}

static void simulation_midi(void *context, McPort port, const uint8_t *bytes, unsigned length) {
    (void)context;
    editor_simulation_midi(port, bytes, length);
}

static void simulation_view(void *context, const McView *view) {
    (void)context;
    const bool program = view->page->display_mode == MC_DISPLAY_PROGRAM ||
        (view->page->display_mode == MC_DISPLAY_AUTO && view->has_program);
    editor_simulation_view(view->page_index, view->page->name, program, view->program, view->action,
                           view->midi_feedback, &view->leds[0][0], view->held_keys, view->bpm,
                           view->menu_open || view->picker_open, view->page_error, view->page->display_group,
                           view->page->bank_offset, view->page->display_theme);
}

__attribute__((export_name("simulate_start")))
void simulate_start(unsigned slot, uint16_t active, McMenuControls controls, uint16_t back_key) {
    simulated_keys = 0;
    const McPlatform platform = {.active_keys = active, .menu_controls = controls, .back_key = back_key,
        .no_expression = controls != MC_MENU_ENCODER && controls != MC_MENU_ENCODER_ONLY, .has_page = simulation_exists,
        .load_page = simulation_load, .show = simulation_view, .midi = simulation_midi};
    mc_controller_init(&simulator, platform, slot, simulated_keys, 0);
    mc_controller_notify_page(&simulator, MC_USB);
    mc_controller_notify_page(&simulator, MC_DIN);
    mc_controller_poll(&simulator, 0, 0);
}

__attribute__((export_name("simulate_advance")))
void simulate_advance(uint32_t elapsed) {
    mc_controller_poll(&simulator, simulated_keys, simulator.now + elapsed);
}

__attribute__((export_name("simulate_receive")))
void simulate_receive(unsigned length) {
    if (length > MC_MIDI_MAX) return;
    for (unsigned i = 0; i < length; ++i) mc_controller_midi(&simulator, MC_USB, midi_input[i]);
    simulate_advance(0);
}

static void simulation_switch(unsigned key, bool pressed) {
    if (pressed) simulated_keys |= (uint16_t)(1u << key);
    else simulated_keys &= (uint16_t)~(1u << key);
    simulate_advance(0);
    simulate_advance(15);
}

__attribute__((export_name("simulate_gesture")))
void simulate_gesture(unsigned key, unsigned gesture) {
    if (key >= MC_KEYS || !(simulator.platform.active_keys & (1u << key))) return;
    if (gesture == 4) {
        for (unsigned press = 0; press < 2; ++press) {
            simulation_switch(key, true);
            simulation_switch(key, false);
        }
        return;
    }
    if (gesture == 0 || gesture == 1 || gesture == 2) simulation_switch(key, true);
    if (gesture == 2) {
        /* Let queued delays finish at their deadlines within the hold. */
        const uint32_t end = simulator.keys[key].down_since + simulator.view.page->long_ms;
        while (simulator.delay_pending && simulator.resume_at > simulator.now &&
               simulator.resume_at < end) simulate_advance(simulator.resume_at - simulator.now);
        if (end > simulator.now) simulate_advance(end - simulator.now);
    }
    if (gesture == 0 || gesture == 3) simulation_switch(key, false);
}
