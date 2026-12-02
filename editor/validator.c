#include "captain/config.h"

#include <string.h>

enum { INPUT_CAPACITY = 512 * 1024 };
static uint8_t input[INPUT_CAPACITY];
static McPage page;

typedef struct { size_t offset, length; } Input;

__attribute__((import_module("editor"), import_name("diagnostic")))
void editor_diagnostic(unsigned line, McParseIssue issue, const char *setting, size_t length);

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

__attribute__((export_name("validate_page")))
bool validate_page(size_t length) {
    if (length > sizeof(input)) return false;
    Input reader = {0, length};
    McParseReport report;
    mc_page_defaults(&page);
    return mc_page_parse_diagnostics(&page, read_byte, &reader, &report, diagnostic);
}
