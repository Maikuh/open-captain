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
static McTrack track;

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

static bool exists(const char *path) {
    FILINFO info;
    return f_stat(path, &info) == FR_OK;
}

static void upload_bytes(const char *path, const uint8_t *bytes, unsigned size) {
    FIL file;
    UINT wrote;
    assert(f_open(&file, path, FA_CREATE_ALWAYS | FA_WRITE) == FR_OK);
    assert(f_write(&file, bytes, size, &wrote) == FR_OK && wrote == size);
    assert(f_close(&file) == FR_OK);
}

static uint32_t crc32(const uint8_t *data, unsigned size) {
    uint32_t crc = UINT32_MAX;
    for (unsigned i = 0; i < size; ++i) {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (crc & 1u ? 0xedb88320u : 0u);
    }
    return ~crc;
}

static void upload_settings(const char *path, const uint8_t *values, unsigned fields) {
    uint8_t record[64] = {'O', 'C', 'S', 1, (uint8_t)fields};
    memcpy(record + 5, values, fields);
    const uint32_t crc = crc32(record, 5 + fields);
    for (unsigned i = 0; i < 4; ++i) record[5 + fields + i] = (uint8_t)(crc >> (8 * i));
    upload_bytes(path, record, 9 + fields);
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
    assert(exists("SETTINGS.BIN") && !exists("SETTINGS.BAK") && !exists("SETTINGS.TMP"));
    mc_storage_unmount();
    assert(mc_storage_load_settings().clock_mode == MC_CLOCK_OFF);
    assert(!mc_storage_save_setting(NULL, MC_SETTING_CLOCK, MC_CLOCK_FOLLOW_USB));
    assert(mc_storage_mount());
    assert(mc_storage_load_settings().clock_mode == MC_CLOCK_SEND_BOTH);
    assert(mc_storage_load_settings().tap_led == MC_TAP_LED_OFF);
    assert(mc_storage_load_settings().track_start == MC_TRACK_START_NEXT_BEAT);
    assert(mc_storage_load_settings().jacks[0] == MC_JACK_SWITCH);
    assert(mc_storage_load_settings().jacks[1] == MC_JACK_EXPRESSION_REVERSED);

    /* A replace interrupted after the rename leaves a damaged record next to its backup. */
    assert(f_rename("SETTINGS.BIN", "SETTINGS.BAK") == FR_OK);
    upload("SETTINGS.BIN", "OCS\x01\x06garbage");
    assert(mc_storage_load_settings().track_start == MC_TRACK_START_NEXT_BEAT);
    assert(mc_storage_save_setting(NULL, MC_SETTING_TRACK_START, MC_TRACK_LOOP_4_BARS));
    assert(mc_storage_load_settings().track_start == MC_TRACK_LOOP_4_BARS);
    assert(mc_storage_load_settings().clock_mode == MC_CLOCK_SEND_BOTH);
    assert(!exists("SETTINGS.BAK"));

    assert(mc_storage_save_setting(NULL, MC_SETTING_CLOCK, MC_CLOCK_FOLLOW_USB));
    assert(mc_storage_load_settings().clock_mode == MC_CLOCK_FOLLOW_USB);
    assert(mc_storage_save_setting(NULL, MC_SETTING_CLOCK, MC_CLOCK_OFF));
    assert(mc_storage_load_settings().clock_mode == MC_CLOCK_OFF);
    assert(!mc_storage_save_setting(NULL, MC_SETTING_TAP_LED, MC_TAP_LED_MODE_COUNT));
    assert(mc_storage_load_settings().tap_led == MC_TAP_LED_OFF);
    assert(mc_storage_save_setting(NULL, MC_SETTING_TAP_LED, MC_TAP_LED_DIM));
    assert(mc_storage_load_settings().tap_led == MC_TAP_LED_DIM);
}

static void test_settings_record_versions(void) {
    /* An older record without the jack fields, then a newer one with an extra field. */
    const uint8_t older[] = {MC_CLOCK_FOLLOW_USB, MC_TAP_LED_OFF, MC_TRACK_LOOP_2_BARS, 1};
    upload_settings("SETTINGS.BIN", older, sizeof(older));
    McSettings settings = mc_storage_load_settings();
    assert(settings.clock_mode == MC_CLOCK_FOLLOW_USB && settings.tap_led == MC_TAP_LED_OFF);
    assert(settings.track_start == MC_TRACK_LOOP_2_BARS && settings.wireless);
    assert(settings.jacks[0] == MC_JACK_SWITCH && settings.jacks[1] == MC_JACK_SWITCH);
    const uint8_t newer[] = {MC_CLOCK_SEND_USB, 0, 0, 0, MC_JACK_EXPRESSION, 99, 7};
    upload_settings("SETTINGS.BIN", newer, sizeof(newer));
    settings = mc_storage_load_settings();
    assert(settings.clock_mode == MC_CLOCK_SEND_USB && !settings.wireless);
    assert(settings.jacks[0] == MC_JACK_EXPRESSION && settings.jacks[1] == MC_JACK_SWITCH);
    assert(f_unlink("SETTINGS.BIN") == FR_OK);
}

static void test_legacy_settings(void) {
    upload("MCLOCK.BIN", "\x01\x03\xa7");
    upload("TAPLED.BIN", "\x01\x01\xa5");
    upload("TRKSYNC.BIN", "\x01\x07\xa3");
    upload("TRKSYNC.BAK", "\x01\x04\xa0");
    upload("WIRELESS.BAK", "\x01\x01\xa5");
    upload("JACK2.BIN", "\x01\x02\xa6");
    McSettings settings = mc_storage_load_settings();
    assert(settings.clock_mode == MC_CLOCK_SEND_BOTH && settings.tap_led == MC_TAP_LED_OFF);
    assert(settings.track_start == MC_TRACK_LOOP_4_BARS && settings.wireless);
    assert(settings.jacks[0] == MC_JACK_SWITCH && settings.jacks[1] == MC_JACK_EXPRESSION);

    /* The first save carries every old value into SETTINGS.BIN and drops the old files. */
    assert(mc_storage_save_setting(NULL, MC_SETTING_JACK_1, MC_JACK_DUAL_SWITCH));
    static const char *const legacy[] = {"MCLOCK.BIN", "TAPLED.BIN", "TRKSYNC.BIN", "TRKSYNC.BAK",
                                         "WIRELESS.BAK", "JACK2.BIN"};
    for (unsigned i = 0; i < sizeof(legacy) / sizeof(legacy[0]); ++i) assert(!exists(legacy[i]));
    mc_storage_unmount();
    assert(mc_storage_mount());
    settings = mc_storage_load_settings();
    assert(settings.clock_mode == MC_CLOCK_SEND_BOTH && settings.tap_led == MC_TAP_LED_OFF);
    assert(settings.track_start == MC_TRACK_LOOP_4_BARS && settings.wireless);
    assert(settings.jacks[0] == MC_JACK_DUAL_SWITCH && settings.jacks[1] == MC_JACK_EXPRESSION);
    assert(f_unlink("SETTINGS.BIN") == FR_OK);
}

static void test_wireless_setting(void) {
    assert(!mc_storage_load_settings().wireless);
    assert(mc_storage_save_setting(NULL, MC_SETTING_WIRELESS, 1));
    mc_storage_unmount();
    assert(!mc_storage_load_settings().wireless);
    assert(mc_storage_mount());
    assert(mc_storage_load_settings().wireless);
    assert(mc_storage_save_setting(NULL, MC_SETTING_WIRELESS, 0));
    mc_storage_unmount();
    assert(mc_storage_mount());
    assert(!mc_storage_load_settings().wireless);
}

static void test_track_recovery(void) {
    const char *const path = "timeengine/timetrack2.txt", *const backup = "timeengine/timetrack2.bak";
    assert(f_rename(path, backup) == FR_OK);
    mc_storage_init_pages();
    assert(mc_storage_track_exists(NULL, 2) && exists(path) && !exists(backup));
    assert(mc_storage_load_track(NULL, 2, &track) && track.length == 3);
    upload(backup, "[1][0][2][9][TimeEngineEND]\n");
    mc_storage_init_pages();
    assert(!exists(backup) && mc_storage_load_track(NULL, 2, &track) && track.length == 3);
}

static void put_le(uint8_t *bytes, unsigned count, uint32_t value) {
    for (unsigned i = 0; i < count; ++i) bytes[i] = (uint8_t)(value >> (i * 8u));
}

/* A bitmap whose pixel index is (x + y) modulo 16, with the red channel following the index. */
static void write_background(int height, unsigned bits, unsigned size) {
    static uint8_t bitmap[54 + 64 + 240 * 120];
    memset(bitmap, 0, sizeof(bitmap));
    bitmap[0] = 'B';
    bitmap[1] = 'M';
    put_le(bitmap + 10, 4, 54 + 64);
    put_le(bitmap + 14, 4, 40);
    put_le(bitmap + 18, 4, 240);
    put_le(bitmap + 22, 4, (uint32_t)height);
    put_le(bitmap + 28, 2, bits);
    for (unsigned i = 0; i < 16; ++i) bitmap[54 + i * 4 + 2] = (uint8_t)(i * 17);
    for (unsigned y = 0; y < 240; ++y)
        for (unsigned x = 0; x < 240; ++x)
            bitmap[118 + (height > 0 ? 239 - y : y) * 120 + x / 2] |= (uint8_t)(((x + y) % 16) << (x & 1 ? 0 : 4));
    FIL file;
    UINT wrote;
    assert(f_open(&file, "background.bmp", FA_CREATE_ALWAYS | FA_WRITE) == FR_OK);
    assert(f_write(&file, bitmap, size, &wrote) == FR_OK && wrote == size && f_close(&file) == FR_OK);
}

static void test_background(void) {
    enum { FULL = 118 + 240 * 120 };
    uint16_t row[MC_BACKGROUND_SIZE];
    mc_background_load();
    assert(!mc_background_available() && !mc_background_row(0, row));
    for (int height = -240; height <= 240; height += 480) {
        write_background(height, 4, FULL);
        mc_background_load();
        assert(mc_background_available() && !mc_background_row(240, row));
        for (unsigned y = 0; y < 240; ++y) {
            assert(mc_background_row(y, row));
            for (unsigned x = 0; x < 240; ++x) assert(row[x] == ((x + y) % 16 * 17 >> 3) << 11);
        }
    }
    const struct { int height; unsigned bits, size; } bad[] = {
        {240, 4, FULL - 1}, {240, 4, 40}, {120, 4, FULL}, {240, 24, FULL}, {240, 8, FULL}, {240, 0, FULL}};
    for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        write_background(bad[i].height, bad[i].bits, bad[i].size);
        mc_background_load();
        assert(!mc_background_available());
    }
    assert(f_unlink("background.bmp") == FR_OK);
    mc_background_load();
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
    assert(!mc_storage_load_page(NULL, 7, &page) && page.error_line == 3);
    upload("supersetup/page7.txt", "[GlobalSetup]\npage_name=[Good]\n");
    assert(mc_storage_load_page(NULL, 7, &page) && !page.error_line);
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
    test_background();
    test_clock_settings();
    test_settings_record_versions();
    test_legacy_settings();
    test_wireless_setting();
    mc_storage_init_pages();
    assert(mc_storage_recall_page() == 0 && mc_storage_page_exists(NULL, 8));

    assert(mc_storage_load_track(NULL, 2, &track));
    assert(track.length == 1 && track.rows[0].at == 476 && track.rows[0].size == 0);
    mc_track_clear(&track);
    assert(mc_track_append(&track, 10, (const uint8_t[]){0x90, 0, 127}, 3));
    assert(mc_track_append(&track, 20, (const uint8_t[]){0xf0, 0x7e, 1, 2, 0xf7}, 5));
    assert(mc_storage_save_track(NULL, 2, &track, 33));
    assert(mc_storage_load_track(NULL, 2, &track));
    assert(track.length == 3 && track.rows[0].at == 10 && mc_track_bytes(&track, 0)[2] == 127);
    assert(track.rows[1].at == 20 && track.rows[1].size == 5 && mc_track_bytes(&track, 1)[4] == 0xf7);
    assert(track.rows[2].at == 33 && track.rows[2].size == 0);
    test_track_recovery();
    uint8_t sysex[MC_MIDI_MAX];
    for (unsigned i = 0; i < MC_MIDI_MAX; ++i) sysex[i] = (uint8_t)(i ? 0x7f : 0xf0);
    sysex[MC_MIDI_MAX - 1] = 0xf7;
    mc_track_clear(&track);
    assert(mc_track_append(&track, 5, sysex, MC_MIDI_MAX));
    assert(mc_storage_save_track(NULL, 2, &track, 86400000u));
    assert(mc_storage_load_track(NULL, 2, &track));
    assert(track.length == 2 && track.rows[0].size == MC_MIDI_MAX &&
           !memcmp(mc_track_bytes(&track, 0), sysex, MC_MIDI_MAX));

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
