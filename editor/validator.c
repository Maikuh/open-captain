#include "captain/config.h"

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
