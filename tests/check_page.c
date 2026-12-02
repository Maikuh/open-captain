#include "captain/config.h"

#include <stdio.h>

static int byte(void *context) {
    FILE *file = context;
    const int result = fgetc(file);
    return result == EOF && ferror(file) ? -2 : result;
}

int main(int argc, char **argv) {
    if (argc <= 1) {
        fprintf(stderr, "Usage: captain_check PAGE.txt ...\n");
        return 2;
    }
    int failed = 0;
    static McPage page;
    for (int i = 1; i < argc; ++i) {
        FILE *file = fopen(argv[i], "rb");
        if (!file) {
            perror(argv[i]);
            failed = 1;
            continue;
        }
        McParseReport report;
        mc_page_defaults(&page);
        const bool okay = mc_page_parse(&page, byte, file, &report);
        fclose(file);
        if (!okay) {
            fprintf(stderr, "%s: %s (%u errors, %u unknown fields)\n",
                    argv[i], report.message, report.errors, report.unknown);
            failed = 1;
        } else {
            printf("%s: %u commands, %u unknown fields\n", argv[i],
                   page.command_count - 1u, report.unknown);
        }
    }
    return failed;
}
