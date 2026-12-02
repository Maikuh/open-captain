#include "hardware.h"
#include "ff.h"
#include "diskio.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>

static McPage page;
static McTrackRow track[MC_TRACK_ROWS];

static void upload(const char *path, const char *contents) {
    FIL file;
    UINT wrote;
    assert(f_open(&file, path, FA_CREATE_ALWAYS | FA_WRITE) == FR_OK);
    assert(f_write(&file, contents, (UINT)strlen(contents), &wrote) == FR_OK && wrote == strlen(contents));
    assert(f_close(&file) == FR_OK);
}

int main(void) {
    assert(!mc_storage_mount());
    assert(mc_disk_blocks() == 128);
    const uint8_t check_byte = 0;
    assert(!mc_disk_write(128, 0, &check_byte, 1));
    assert(!mc_disk_write(127, 511, &check_byte, 2));
    assert(mc_storage_format());
    assert(mc_storage_mount());
    mc_storage_init_pages();
    assert(mc_storage_page_exists(NULL, 0));
    assert(mc_storage_page_exists(NULL, 1));

    upload("supersetup/page8.txt", "[GlobalSetup]\r\npage_name=[Test bank]\r\n"
           "[key1]\r\nshort_dw1=[1][NT][0][127]\r\n");
    upload("supersetup/page0.txt", "[GlobalSetup]\npage_name=[Main]\n");
    upload("timeengine/timetrack2.txt", "[1] [0] [2] [476] [TimeEngineEND]\r\n");
    mc_storage_init_pages();
    assert(mc_storage_load_page(NULL, 8, &page) && strcmp(page.name, "Test bank") == 0);
    assert(mc_storage_page_exists(NULL, 0) && !mc_storage_page_exists(NULL, 1));
    /* v0.1: mode byte, five saved pages, XOR checksum. */
    upload("STATE.BIN", "\x02\x08\x01\x02\x03\x04\xab");
    mc_storage_init_pages();
    assert(mc_storage_recall_page() == 8);
    mc_storage_remember_page(NULL, 0);
    mc_storage_poll(1510);
    mc_storage_unmount();
    assert(mc_storage_mount());
    mc_storage_init_pages();
    assert(mc_storage_recall_page() == 0);

    unsigned length = MC_TRACK_ROWS;
    assert(mc_storage_load_track(NULL, 2, track, &length));
    assert(length == 1 && track[0].at == 476 && track[0].size == 0);
    track[0] = (McTrackRow){.at = 10, .size = 3, .bytes = {0x90, 0, 127}};
    track[1] = (McTrackRow){.at = 20, .size = 5, .bytes = {0xf0, 0x7e, 1, 2, 0xf7}};
    assert(mc_storage_save_track(NULL, 2, track, 2, 33));
    length = MC_TRACK_ROWS;
    assert(mc_storage_load_track(NULL, 2, track, &length));
    assert(length == 3 && track[0].at == 10 && track[0].bytes[2] == 127);
    assert(track[1].at == 20 && track[1].size == 5 && track[1].bytes[4] == 0xf7);
    assert(track[2].at == 33 && track[2].size == 0);
    mc_storage_unmount();
    puts("FAT storage checks passed");
    return 0;
}
