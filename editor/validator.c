#include "captain/config.h"
#include "captain/controller.h"

#include <string.h>

enum { INPUT_CAPACITY = 512 * 1024 };
static uint8_t input[INPUT_CAPACITY];
static uint8_t slots[MC_PAGES];
static McPage page;

typedef struct { size_t offset, length; } Input;

__attribute__((import_module("editor"), import_name("diagnostic")))
void editor_diagnostic(unsigned line, McParseIssue issue, const char *setting, size_t length);
__attribute__((import_module("editor"), import_name("page_link")))
void editor_page_link(unsigned key, unsigned step, unsigned event,
                      unsigned target, unsigned missing);

static int read_byte(void *context) {
    Input *reader = context;
    return reader->offset < reader->length ? input[reader->offset++] : -1;
}

static void diagnostic(void *context, unsigned line, McParseIssue issue, const char *setting) {
    (void)context;
    editor_diagnostic(line, issue, setting, setting ? strlen(setting) : 0);
}

__attribute__((export_name("input_address")))
uint8_t *input_address(void) { return input; }

__attribute__((export_name("input_capacity")))
size_t input_capacity(void) { return sizeof(input); }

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
    return mc_page_parse_diagnostics(&page, read_byte, &reader, &report, diagnostic);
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
void simulate_start(unsigned slot, uint16_t active, McMenuControls controls) {
    simulated_keys = 0;
    const McPlatform platform = {.active_keys = active, .menu_controls = controls,
        .no_expression = controls != MC_MENU_ENCODER, .has_page = simulation_exists,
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
    for (unsigned i = 0; i < length; ++i) mc_controller_midi(&simulator, MC_USB, input[i]);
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
