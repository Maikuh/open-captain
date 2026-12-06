#include "hardware.h"
#include "ff.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    const uint8_t *data;
    size_t size, used;
} Input;

static int next_byte(void *context) {
    Input *input = context;
    return input->used < input->size ? input->data[input->used++] : -1;
}

/* The first byte picks the page parser or the Time Engine track loader. */
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static McPage page;
    static McTrackRow rows[MC_TRACK_ROWS];
    static bool mounted;
    if (!size) return 0;
    if (!(data[0] & 1)) {
        Input input = {data + 1, size - 1, 0};
        McParseReport report;
        mc_page_defaults(&page);
        mc_page_parse(&page, next_byte, &input, &report);
        return 0;
    }
    if (!mounted) mounted = mc_storage_format() && mc_storage_mount();
    if (!mounted || size > 16384) return 0;
    FIL file;
    UINT wrote;
    if (f_open(&file, "timeengine/timetrack1.txt", FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) return 0;
    f_write(&file, data + 1, (UINT)(size - 1), &wrote);
    f_close(&file);
    mc_storage_init_pages();
    unsigned length = MC_TRACK_ROWS;
    if (mc_storage_load_track(NULL, 1, rows, &length) && length)
        mc_storage_save_track(NULL, 1, rows, length - 1, rows[length - 1].at);
    return 0;
}
