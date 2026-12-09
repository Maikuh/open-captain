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

static void test_calibration(void) {
    McExpressionCalibration loaded[MC_EXPRESSION_INPUTS];
    McExpressionCalibration wanted[MC_EXPRESSION_INPUTS] = {{550, 3150}, {0}};
    mc_storage_load_calibration(loaded);
    assert(!loaded[0].heel && !loaded[0].toe && !loaded[1].heel && !loaded[1].toe);
    assert(mc_storage_save_calibration(wanted));
    assert(f_mkdir("EXPCAL1.BIN") == FR_OK);
    wanted[1] = (McExpressionCalibration){3890, 640};
    assert(!mc_storage_save_calibration(wanted));
    mc_storage_load_calibration(loaded);
    assert(loaded[0].heel == 550 && loaded[0].toe == 3150 && !loaded[1].heel);
    assert(f_unlink("EXPCAL1.BIN") == FR_OK);
    assert(mc_storage_save_calibration(wanted));

    mc_storage_unmount();
    assert(!mc_storage_save_calibration(wanted));
    assert(mc_storage_mount());
    mc_storage_load_calibration(loaded);
    assert(loaded[0].heel == 550 && loaded[0].toe == 3150);
    assert(loaded[1].heel == 3890 && loaded[1].toe == 640);
    /* An exact-length record with a bad checksum falls back to the older data. */
    FIL file;
    UINT written;
    const uint8_t damaged = 0;
    assert(f_open(&file, "EXPCAL1.BIN", FA_WRITE) == FR_OK);
    assert(f_lseek(&file, 10) == FR_OK);
    assert(f_write(&file, &damaged, 1, &written) == FR_OK && written == 1);
    assert(f_close(&file) == FR_OK);
    mc_storage_load_calibration(loaded);
    assert(loaded[0].heel == 550 && loaded[0].toe == 3150 && !loaded[1].heel);
    wanted[0] = (McExpressionCalibration){0};
    assert(mc_storage_save_calibration(wanted));
    mc_storage_load_calibration(loaded);
    assert(!loaded[0].heel && !loaded[0].toe && loaded[1].heel == 3890 && loaded[1].toe == 640);
}

static void test_clock_settings(void) {
    assert(mc_storage_load_settings().clock_mode == MC_CLOCK_OFF);
    assert(mc_storage_load_settings().tap_led == MC_TAP_LED_DIM);
    assert(mc_storage_load_settings().track_start == MC_TRACK_START_IMMEDIATE);
    assert(mc_storage_save_setting(NULL, MC_SETTING_CLOCK, MC_CLOCK_SEND_BOTH));
    assert(mc_storage_save_setting(NULL, MC_SETTING_TAP_LED, MC_TAP_LED_OFF));
    assert(mc_storage_save_setting(NULL, MC_SETTING_TRACK_START, MC_TRACK_START_NEXT_BEAT));
    assert(mc_storage_load_settings().jacks[0] == MC_JACK_SWITCH);
    assert(mc_storage_save_setting(NULL, MC_SETTING_JACK_2, MC_JACK_EXPRESSION_REVERSED));
    assert(!mc_storage_save_setting(NULL, MC_SETTING_JACK_1, MC_JACK_MODE_COUNT));
    mc_storage_unmount();
    assert(mc_storage_load_settings().clock_mode == MC_CLOCK_OFF);
    assert(!mc_storage_save_setting(NULL, MC_SETTING_CLOCK, MC_CLOCK_FOLLOW_USB));
    assert(mc_storage_mount());
    assert(mc_storage_load_settings().clock_mode == MC_CLOCK_SEND_BOTH);
    assert(mc_storage_load_settings().tap_led == MC_TAP_LED_OFF);
    assert(mc_storage_load_settings().track_start == MC_TRACK_START_NEXT_BEAT);
    assert(mc_storage_load_settings().jacks[0] == MC_JACK_SWITCH);
    assert(mc_storage_load_settings().jacks[1] == MC_JACK_EXPRESSION_REVERSED);
    assert(f_rename("TRKSYNC.BIN", "TRKSYNC.BAK") == FR_OK);
    upload("TRKSYNC.BIN", "\x01\x07\xa3");
    assert(mc_storage_load_settings().track_start == MC_TRACK_START_NEXT_BEAT);
    assert(mc_storage_save_setting(NULL, MC_SETTING_TRACK_START, MC_TRACK_LOOP_4_BARS));
    assert(mc_storage_load_settings().track_start == MC_TRACK_LOOP_4_BARS);

    assert(f_rename("MCLOCK.BIN", "MCLOCK.BAK") == FR_OK);
    upload("MCLOCK.BIN", "\x01\x06\xa2");
    assert(mc_storage_load_settings().clock_mode == MC_CLOCK_SEND_BOTH);
    assert(mc_storage_save_setting(NULL, MC_SETTING_CLOCK, MC_CLOCK_FOLLOW_USB));
    assert(mc_storage_load_settings().clock_mode == MC_CLOCK_FOLLOW_USB);
    assert(mc_storage_save_setting(NULL, MC_SETTING_CLOCK, MC_CLOCK_OFF));
    assert(mc_storage_load_settings().clock_mode == MC_CLOCK_OFF);
    assert(!mc_storage_save_setting(NULL, MC_SETTING_TAP_LED, MC_TAP_LED_MODE_COUNT));
    assert(mc_storage_load_settings().tap_led == MC_TAP_LED_OFF);
    assert(mc_storage_save_setting(NULL, MC_SETTING_TAP_LED, MC_TAP_LED_DIM));
    assert(mc_storage_load_settings().tap_led == MC_TAP_LED_DIM);
}

static void test_wireless_setting(void) {
    assert(!mc_storage_load_settings().wireless);
    assert(mc_storage_save_setting(NULL, MC_SETTING_WIRELESS, 1));
    mc_storage_unmount();
    assert(!mc_storage_load_settings().wireless);
    assert(mc_storage_mount());
    assert(mc_storage_load_settings().wireless);
    assert(f_rename("WIRELESS.BIN", "WIRELESS.BAK") == FR_OK);
    upload("WIRELESS.BIN", "\x01\x07\xa3");
    assert(mc_storage_load_settings().wireless);
    assert(mc_storage_save_setting(NULL, MC_SETTING_WIRELESS, 0));
    mc_storage_unmount();
    assert(mc_storage_mount());
    assert(!mc_storage_load_settings().wireless);
}

int main(void) {
    assert(!mc_storage_mount());
    assert(mc_disk_blocks() == 128);
    const uint8_t check_byte = 0;
    assert(!mc_disk_write(128, 0, &check_byte, 1));
    assert(!mc_disk_write(127, 511, &check_byte, 2));
    assert(mc_storage_format());
    assert(mc_storage_mount());
    FIL volume;
    char capacity[4] = {0};
    UINT size;
    assert(f_open(&volume, "VOLUME.ID", FA_READ) == FR_OK);
    assert(f_read(&volume, capacity, sizeof(capacity), &size) == FR_OK && size == 3);
    assert(!strcmp(capacity, "64\n") && f_close(&volume) == FR_OK);
    mc_storage_init_pages();
    assert(mc_storage_page_exists(NULL, 0));
    assert(mc_storage_page_exists(NULL, 1));

    upload("supersetup/page8.txt", "[GlobalSetup]\r\npage_name=[Test bank]\r\n"
           "[key1]\r\nshort_dw1=[1][NT][0][127]\r\n");
    upload("supersetup/page0.txt", "[GlobalSetup]\npage_name=[Main]\n");
    upload("supersetup/page09.txt", "[GlobalSetup]\npage_name=[Padded]\n");
    upload("timeengine/timetrack2.txt", "[1] [0] [2] [476] [TimeEngineEND]\r\n");
    mc_storage_init_pages();
    assert(mc_storage_load_page(NULL, 8, &page) && strcmp(page.name, "Test bank") == 0);
    assert(mc_storage_page_exists(NULL, 0) && !mc_storage_page_exists(NULL, 1));
    assert(!mc_storage_page_exists(NULL, 9));
    upload("supersetup/page7.txt", "[GlobalSetup]\npage_name=[Bad]\ndisplay_mode=[label]\n");
    mc_storage_init_pages();
    unsigned error_page;
    assert(!mc_storage_load_page(NULL, 7, &page) && mc_storage_page_error_line(&error_page) == 3 && error_page == 7);
    assert(mc_storage_load_page(NULL, 8, &page) && mc_storage_page_error_line(&error_page) == 3);
    upload("supersetup/page7.txt", "[GlobalSetup]\npage_name=[Good]\n");
    assert(mc_storage_load_page(NULL, 7, &page) && !mc_storage_page_error_line(&error_page));
    assert(f_unlink("supersetup/page7.txt") == FR_OK && f_unlink("supersetup/page09.txt") == FR_OK);
    mc_storage_init_pages();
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
    FILINFO hidden;
    assert(f_stat(".fseventsd/no_log", &hidden) == FR_OK && f_stat(".metadata_never_index", &hidden) == FR_OK);
    test_calibration();
    test_clock_settings();
    test_wireless_setting();
    mc_storage_init_pages();
    assert(mc_storage_recall_page() == 0 && mc_storage_page_exists(NULL, 8));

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
    track[0] = (McTrackRow){.at = 5, .size = MC_MIDI_MAX};
    for (unsigned i = 0; i < MC_MIDI_MAX; ++i) track[0].bytes[i] = (uint8_t)(i ? 0x7f : 0xf0);
    track[0].bytes[MC_MIDI_MAX - 1] = 0xf7;
    assert(mc_storage_save_track(NULL, 2, track, 1, 86400000u));
    length = MC_TRACK_ROWS;
    assert(mc_storage_load_track(NULL, 2, track, &length));
    assert(length == 2 && track[0].size == MC_MIDI_MAX && track[0].bytes[MC_MIDI_MAX - 1] == 0xf7);

    /* Save a just-selected page before handing the drive to the host. */
    mc_storage_remember_page(NULL, 8);
    assert(mc_storage_flush() && mc_disk_state_load() == 8);
    mc_storage_unmount();
    assert(mc_storage_mount());
    mc_storage_init_pages();
    assert(mc_storage_recall_page() == 8 && mc_storage_page_on_disk(8));
    assert(f_unlink("supersetup/page8.txt") == FR_OK);
    assert(f_unlink("supersetup/page0.txt") == FR_OK);
    mc_storage_unmount();
    assert(mc_storage_mount());
    mc_storage_init_pages();
    assert(!mc_storage_page_on_disk(0) && mc_storage_page_exists(NULL, 0));
    mc_storage_unmount();
    puts("FAT storage checks passed");
    return 0;
}
