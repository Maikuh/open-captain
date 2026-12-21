#include "hardware.h"

#include "ff.h"
#include "diskio.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define STATE_PATH "STATE.BIN"

static FATFS filesystem;
/* File operations run one at a time on core zero and never nest. Static buffers keep a
   FIL (with its 512-byte sector buffer) and line buffers off the 4 KiB stack. */
static FIL file;
static bool valid;
static uint8_t pages[MC_PAGES];
static uint8_t tracks[MC_TRACKS + 1];
static uint8_t history_page;
static bool history_dirty;
static uint32_t history_changed, storage_now;

static const char page_directory[] = "supersetup";

static bool open_marker(void) {
    char marker[7] = {0};
    UINT count = 0;
    if (f_open(&file, "OPENCP.ID", FA_READ) != FR_OK) return false;
    const FRESULT result = f_read(&file, marker, sizeof(marker), &count);
    f_close(&file);
    return result == FR_OK && count == 6 && !memcmp(marker, "OPEN1\n", 6);
}

bool mc_storage_mount(void) {
    valid = mc_disk_blocks() && f_mount(&filesystem, "", 1) == FR_OK && open_marker();
    if (!valid) mc_storage_unmount();
    return valid;
}

void mc_storage_unmount(void) {
    f_mount(NULL, "", 0);
    valid = false;
}

static bool write_file(const char *path, const void *data, unsigned size) {
    UINT wrote;
    if (f_open(&file, path, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) return false;
    const FRESULT result = f_write(&file, data, size, &wrote);
    const FRESULT closed = f_close(&file);
    return result == FR_OK && wrote == size && closed == FR_OK;
}

/* Keep macOS from writing Spotlight, trash and event logs onto the small drive. */
static bool add_marker(const char *path) {
    FILINFO info;
    return f_stat(path, &info) == FR_OK || write_file(path, "", 0);
}

void mc_storage_hide_host_metadata(void) {
    if (!valid) return;
    add_marker(".metadata_never_index");
    add_marker(".Trashes");
    FILINFO info;
    if (f_stat(".fseventsd", &info) == FR_OK || f_mkdir(".fseventsd") == FR_OK) add_marker(".fseventsd/no_log");
    mc_disk_sync();
}

bool mc_storage_format(void) {
    static const MKFS_PARM options = {.fmt = FM_FAT | FM_SFD, .n_fat = 2, .n_root = 128};
    static uint8_t work[MC_DISK_BLOCK_SIZE];
    mc_storage_unmount();
    if (!mc_disk_blocks() || f_mkfs("", &options, work, sizeof(work)) != FR_OK ||
        f_mount(&filesystem, "", 1) != FR_OK) return false;
    if (f_setlabel("OPENCP") != FR_OK) return false;
    if (f_mkdir(page_directory) != FR_OK) return false;
    const char *capacity = CAPTAIN_RAM_TRIAL ? "64\n" : "512\n";
    if (!write_file("VOLUME.ID", capacity, strlen(capacity))) return false;
    if (f_mkdir("timeengine") != FR_OK || !write_file("OPENCP.ID", "OPEN1\n", 6)) return false;
    valid = true;
    mc_storage_hide_host_metadata();
    valid = mc_disk_sync();
    return valid;
}

/* Keep an older copy while writing the next calibration record. */
enum { CAL_RECORD_BYTES = 20, CAL_SEQUENCE = 4, CAL_ENDPOINTS = 8, CAL_CHECKSUM = 16 };
static const char *const calibration_path[] = {"EXPCAL0.BIN", "EXPCAL1.BIN"};
static const uint8_t calibration_magic[] = {'E', 'X', 'P', 1};

static uint32_t read_le(const uint8_t *bytes, unsigned count) {
    uint32_t value = 0;
    for (unsigned i = 0; i < count; ++i) value |= (uint32_t)bytes[i] << (i * 8u);
    return value;
}

static void write_le(uint8_t *bytes, unsigned count, uint32_t value) {
    for (unsigned i = 0; i < count; ++i) bytes[i] = (uint8_t)(value >> (i * 8u));
}

static uint32_t crc32(const uint8_t *data, unsigned size) {
    uint32_t crc = UINT32_MAX;
    for (unsigned i = 0; i < size; ++i) {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (crc & 1u ? 0xedb88320u : 0u);
    }
    return ~crc;
}

static McExpressionCalibration calibration_at(const uint8_t *record, unsigned input) {
    const uint8_t *endpoint = record + CAL_ENDPOINTS + input * 4u;
    return (McExpressionCalibration){(uint16_t)read_le(endpoint, 2), (uint16_t)read_le(endpoint + 2, 2)};
}

static bool valid_calibration(McExpressionCalibration calibration) {
    return (!calibration.heel && !calibration.toe) || mc_expression_calibrated(calibration);
}

static bool read_calibration(unsigned slot, uint8_t *record) {
    UINT size = 0;
    if (f_open(&file, calibration_path[slot], FA_READ) != FR_OK) return false;
    const FRESULT result = f_read(&file, record, CAL_RECORD_BYTES + 1u, &size);
    if (f_close(&file) != FR_OK || result != FR_OK || size != CAL_RECORD_BYTES) return false;
    if (memcmp(record, calibration_magic, sizeof(calibration_magic)) ||
        read_le(record + CAL_CHECKSUM, 4) != crc32(record, CAL_CHECKSUM)) return false;
    for (unsigned i = 0; i < MC_EXPRESSION_INPUTS; ++i) {
        if (!valid_calibration(calibration_at(record, i))) return false;
    }
    return true;
}

static int latest_calibration(uint8_t (*records)[CAL_RECORD_BYTES + 1u]) {
    if (!valid) return -1;
    const bool first = read_calibration(0, records[0]);
    const bool second = read_calibration(1, records[1]);
    if (!first) return second ? 1 : -1;
    if (!second) return 0;
    const uint32_t first_sequence = read_le(records[0] + CAL_SEQUENCE, 4);
    const uint32_t second_sequence = read_le(records[1] + CAL_SEQUENCE, 4);
    const uint32_t age = second_sequence - first_sequence;
    return age && age < UINT32_C(0x80000000) ? 1 : 0;
}

void mc_storage_load_calibration(McExpressionCalibration calibration[MC_EXPRESSION_INPUTS]) {
    uint8_t records[2][CAL_RECORD_BYTES + 1u];
    const int latest = latest_calibration(records);
    for (unsigned i = 0; i < MC_EXPRESSION_INPUTS; ++i) {
        calibration[i] = latest < 0 ? (McExpressionCalibration){0} : calibration_at(records[latest], i);
    }
}

bool mc_storage_save_calibration(const McExpressionCalibration calibration[MC_EXPRESSION_INPUTS]) {
    if (!valid) return false;
    uint8_t record[CAL_RECORD_BYTES];
    memcpy(record, calibration_magic, sizeof(calibration_magic));
    for (unsigned i = 0; i < MC_EXPRESSION_INPUTS; ++i) {
        if (!valid_calibration(calibration[i])) return false;
        uint8_t *endpoint = record + CAL_ENDPOINTS + i * 4u;
        write_le(endpoint, 2, calibration[i].heel);
        write_le(endpoint + 2, 2, calibration[i].toe);
    }
    uint8_t records[2][CAL_RECORD_BYTES + 1u];
    const int latest = latest_calibration(records);
    if (latest >= 0 && !memcmp(record + CAL_ENDPOINTS, records[latest] + CAL_ENDPOINTS,
                              CAL_CHECKSUM - CAL_ENDPOINTS)) return mc_disk_sync();
    const uint32_t sequence = latest < 0 ? 0 : read_le(records[latest] + CAL_SEQUENCE, 4) + 1u;
    write_le(record + CAL_SEQUENCE, 4, sequence);
    write_le(record + CAL_CHECKSUM, 4, crc32(record, CAL_CHECKSUM));
    return write_file(calibration_path[latest == 0 ? 1 : 0], record, sizeof(record)) && mc_disk_sync();
}

static int numbered_file(const char *name, const char *prefix, const char *extension, unsigned limit) {
    const size_t size = strlen(prefix);
    if (strncasecmp(name, prefix, size) || name[size] < '0' || name[size] > '9') return -1;
    /* Pages load as pageN.txt, so page01.txt would never open. */
    if (name[size] == '0' && name[size + 1] >= '0' && name[size + 1] <= '9') return -1;
    char *end;
    unsigned long value = strtoul(name + size, &end, 10);
    if (strcasecmp(end, extension) || value >= limit) return -1;
    return (int)value;
}

static void inventory(const char *dir, const char *prefix, const char *extension, uint8_t *entries,
                      unsigned limit) {
    DIR directory_handle;
    FILINFO item;
    if (f_opendir(&directory_handle, dir) != FR_OK) return;
    while (f_readdir(&directory_handle, &item) == FR_OK && item.fname[0]) {
        if (item.fattrib & AM_DIR) continue;
        const int id = numbered_file(item.fname, prefix, extension, limit);
        if (id >= 0) entries[id] = 1;
    }
    f_closedir(&directory_handle);
}

static void track_path(char path[48], unsigned track, const char *extension) {
    snprintf(path, 48, "timeengine/timetrack%u.%s", track, extension);
}

/* A power cut while saving can leave a track only as its backup. A backup next to its
   track is stale and would otherwise bring that track back after the user deletes it. */
static void recover_tracks(void) {
    uint8_t backups[MC_TRACKS + 1] = {0};
    inventory("timeengine", "timetrack", ".bak", backups, MC_TRACKS + 1);
    for (unsigned i = 1; i <= MC_TRACKS; ++i) {
        if (!backups[i]) continue;
        char path[48], backup[48];
        track_path(path, i, "txt");
        track_path(backup, i, "bak");
        if (tracks[i]) f_unlink(backup);
        else tracks[i] = f_rename(backup, path) == FR_OK;
    }
}

void mc_storage_init_pages(void) {
    history_page = 0;
    memset(pages, 0, sizeof(pages));
    memset(tracks, 0, sizeof(tracks));
    history_dirty = false;
    if (!valid) return;
    inventory(page_directory, "page", ".txt", pages, MC_PAGES);
    inventory("timeengine", "timetrack", ".txt", tracks, MC_TRACKS + 1);
    recover_tracks();
    const int logged = mc_disk_state_load();
    if (logged >= 0 && logged < (int)MC_PAGES) {
        history_page = (uint8_t)logged;
        return;
    }
    /* Before 0.2.30 the history lived in STATE.BIN on the drive. */
    if (f_open(&file, STATE_PATH, FA_READ) == FR_OK) {
        /* v0.1 records stored the SuperMode page at the same byte offset. */
        uint8_t state[8];
        UINT size;
        if (f_read(&file, state, sizeof(state), &size) == FR_OK &&
            ((size == 3 && state[0] == 1) || size == 7)) {
            uint8_t check = 0xa5;
            for (unsigned i = 0; i + 1 < size; ++i) check ^= state[i];
            if (check == state[size - 1] && state[1] < MC_PAGES) history_page = state[1];
        }
        f_close(&file);
    }
}

bool mc_storage_page_on_disk(unsigned page) { return valid && page < MC_PAGES && pages[page]; }

bool mc_storage_page_exists(void *context, unsigned page) {
    (void)context;
    if (page >= MC_PAGES) return false;
    if (pages[page]) return true;
    if (page > 1) return false;
    for (unsigned i = 0; i < MC_PAGES; ++i) if (pages[i]) return false;
    return true;
}

typedef struct { FIL *file; uint8_t block[MC_DISK_BLOCK_SIZE]; UINT used, size; } Reader;

static int read_byte(void *context) {
    Reader *r = context;
    if (r->used == r->size) {
        r->used = 0;
        if (f_read(r->file, r->block, sizeof(r->block), &r->size) != FR_OK) return -2;
        if (!r->size) return -1;
    }
    return r->block[r->used++];
}

static bool parse_path(const char *path, McPage *target) {
    static Reader reader;
    if (f_open(&file, path, FA_READ) != FR_OK) return false;
    reader.file = &file;
    reader.used = reader.size = 0;
    McParseReport report;
    const bool parsed = mc_page_parse(target, read_byte, &reader, &report);
    f_close(&file);
    return parsed;
}

bool mc_storage_load_page(void *context, unsigned page, McPage *target) {
    if (!mc_storage_page_exists(context, page)) return false;
    if (!pages[page]) {
        mc_page_demo(target, page, MC_BOARD_ACTIVE_KEYS, MC_BOARD_MENU_CONTROLS);
        return true;
    }
    char path[32];
    snprintf(path, sizeof(path), "%s/page%u.txt", page_directory, page);
    mc_page_defaults(target);
    return parse_path(path, target);
}

unsigned mc_storage_recall_page(void) {
    if (mc_storage_page_exists(NULL, history_page)) return history_page;
    for (unsigned i = 0; i < MC_PAGES; ++i) if (mc_storage_page_exists(NULL, i)) return i;
    return 0;
}

void mc_storage_remember_page(void *context, unsigned page) {
    (void)context;
    if (!valid || history_page == page) return;
    history_page = (uint8_t)page;
    history_changed = storage_now;
    history_dirty = true;
}

bool mc_storage_flush(void) {
    if (history_dirty) {
        if (!mc_disk_state_store(history_page)) return false;
        history_dirty = false;
    }
    return mc_disk_sync();
}

void mc_storage_poll(uint32_t now) {
    storage_now = now;
    if (history_dirty && now - history_changed >= 1500 && !mc_storage_flush())
        history_changed = now;
}

bool mc_storage_track_exists(void *context, unsigned track) {
    (void)context;
    return valid && track && track <= MC_TRACKS && tracks[track];
}

static int read_track_line(Reader *reader, char *line, unsigned capacity) {
    unsigned size = 0;
    int c;
    while ((c = read_byte(reader)) >= 0 && c != '\n') {
        if (size + 1 >= capacity || !c) return -1;
        if (c != '\r') line[size++] = (char)c;
    }
    line[size] = 0;
    return c == -2 ? -1 : (c >= 0 || size) ? 1 : 0;
}

static bool track_octet(const char *text, uint8_t *byte) {
    char *end;
    const unsigned long value = strtoul(text, &end, 16);
    if (!*text || *end || strlen(text) != 2 || value > 255) return false;
    *byte = (uint8_t)value;
    return true;
}

static bool decimal(const char *text, unsigned max, unsigned *out) {
    if (*text < '0' || *text > '9') return false;
    char *end;
    const unsigned long v = strtoul(text, &end, 10);
    if (*end || v > max) return false;
    *out = (unsigned)v;
    return true;
}

static bool raw_track_message(char *const *fields, unsigned length, uint8_t data[MC_MIDI_MAX]) {
    if (!length || length > MC_MIDI_MAX) return false;
    for (unsigned i = 0; i < length; ++i) if (!track_octet(fields[i], &data[i])) return false;
    if (data[0] == 0xf0) {
        if (length < 2 || data[length - 1] != 0xf7) return false;
        --length;
    } else if (mc_midi_size(data[0]) != length) return false;
    for (unsigned i = 1; i < length; ++i) if (data[i] > 127) return false;
    return true;
}

static bool legacy_key(const char *token, const char *step, uint8_t data[3]) {
    static const char *const events[] = {"shortdown", "long", "shortup", "longup"};
    if (strncasecmp(token, "key", 3) || strlen(token) < 5) return false;
    const int key = mc_key_number(token[3]);
    unsigned n;
    if (key < 0 || !decimal(step, MC_STEPS, &n) || !n) return false;
    for (unsigned i = 0; i < MC_EVENTS; ++i) {
        if (!strcasecmp(token + 4, events[i])) {
            data[0] = (uint8_t)key;
            data[1] = (uint8_t)i;
            data[2] = (uint8_t)(n - 1);
            return true;
        }
    }
    return false;
}

static bool legacy_midi(char *const *fields, unsigned left, unsigned *read, uint8_t *data,
                        unsigned *length) {
    unsigned candidate;
    if (!strcasecmp(fields[0], "SystemEX")) {
        data[0] = 0xf0;
        for (unsigned i = 1; i < left && i < MC_MIDI_MAX - 1; ++i) {
            if (!strcasecmp(fields[i], "END")) {
                data[i] = 0xf7;
                *read = *length = i + 1;
                return true;
            }
            if (!decimal(fields[i], 127, &candidate)) return false;
            data[i] = (uint8_t)candidate;
        }
        return false;
    }
    if (left < 4 || !decimal(fields[0], 16, &candidate) || !candidate) return false;
    const unsigned channel = candidate - 1u;
    const char *type = fields[1];
    unsigned first, second = 0;
    if (!decimal(fields[2], 127, &first)) return false;
    if (strcasecmp(type, "PC") && !decimal(fields[3], 127, &second)) return false;
    unsigned status = 0;
    if (!strcasecmp(type, "PC")) status = 0xc0;
    else if (!strcasecmp(type, "CC")) status = 0xb0;
    else if (!strcasecmp(type, "NT")) status = 0x90;
    if (!status) return false;
    data[0] = (uint8_t)(status | channel);
    data[1] = (uint8_t)first;
    data[2] = (uint8_t)second;
    *length = status == 0xc0 ? 2 : 3;
    *read = 4;
    return true;
}

static bool parse_track_row(char *line, uint32_t *at, McTrack *track, bool *ended) {
    char *state;
    static char *fields[MC_MIDI_MAX + 8];
    unsigned count = 0;
    for (char *token = strtok_r(line, "[] \t", &state); token; token = strtok_r(NULL, "[] \t", &state)) {
        if (count == sizeof(fields) / sizeof(fields[0])) return false;
        fields[count++] = token;
    }
    unsigned delta, unused;
    if (*ended || count < 5 || !decimal(fields[0], 65535, &unused) ||
        !decimal(fields[1], 255, &unused) || !decimal(fields[2], 255, &unused) ||
        !decimal(fields[3], 86400000u - *at, &delta)) return false;
    *at += delta;
    uint8_t data[MC_MIDI_MAX];
    if (!strcasecmp(fields[4], "TimeEngineEND")) {
        *ended = true;
        return mc_track_append(track, *at, NULL, 0);
    }
    if (!strcasecmp(fields[4], "MIDI")) {
        return raw_track_message(fields + 5, count - 5, data) &&
            mc_track_append(track, *at, data, count - 5);
    }
    unsigned i = 4;
    if (count >= 6 && legacy_key(fields[i], fields[i + 1], data)) {
        /* OEM records may carry both a key action and its resolved messages.
           Prefer the resolved bytes when they are present to avoid duplicates. */
        i += 2;
        if (i == count) return mc_track_append(track, *at, data, 3);
    }
    while (i < count) {
        unsigned read, length;
        if (!legacy_midi(fields + i, count - i, &read, data, &length) ||
            !mc_track_append(track, *at, data, length)) return false;
        i += read;
    }
    return true;
}

bool mc_storage_load_track(void *context, unsigned number, McTrack *track) {
    (void)context;
    mc_track_clear(track);
    if (!mc_storage_track_exists(NULL, number)) return false;
    static char path[48], line[512];
    static Reader reader;
    track_path(path, number, "txt");
    if (f_open(&file, path, FA_READ) != FR_OK) return false;
    reader = (Reader){.file = &file};
    uint32_t at = 0;
    bool okay = true, ended = false;
    int result;
    while ((result = read_track_line(&reader, line, sizeof(line))) > 0) {
        char *first = line + strspn(line, " \t");
        if (!*first || *first == '#' || *first == '/') continue;
        if (!parse_track_row(first, &at, track, &ended)) {
            okay = false;
            break;
        }
    }
    if (result < 0) okay = false;
    f_close(&file);
    return okay && track->length;
}

static bool record_line(FIL *file, const char *line, unsigned length) {
    UINT size;
    return f_write(file, line, length, &size) == FR_OK && size == length;
}

static bool replace(const char *temp, const char *path, const char *backup) {
    const bool existing = f_stat(path, NULL) == FR_OK;
    if (existing) {
        f_unlink(backup);
        if (f_rename(path, backup) != FR_OK) return false;
    }
    if (f_rename(temp, path) != FR_OK) {
        if (existing) f_rename(backup, path);
        return false;
    }
    if (existing) f_unlink(backup);
    return mc_disk_sync();
}

/* One record holds every menu setting: magic, field count, one byte per McSetting, CRC32.
   A newer firmware may append fields; fields missing from an older record read as 0. */
enum { SETTINGS_HEADER = 5, SETTINGS_MAX_FIELDS = 32 };
static const uint8_t settings_magic[] = {'O', 'C', 'S', 1};
static const char settings_path[] = "SETTINGS.BIN", settings_temp[] = "SETTINGS.TMP",
                  settings_backup[] = "SETTINGS.BAK";
static const uint8_t setting_counts[MC_SETTING_COUNT] = {
    [MC_SETTING_CLOCK] = MC_CLOCK_MODE_COUNT, [MC_SETTING_TAP_LED] = MC_TAP_LED_MODE_COUNT,
    [MC_SETTING_TRACK_START] = MC_TRACK_START_MODE_COUNT, [MC_SETTING_WIRELESS] = 2,
    [MC_SETTING_JACK_1] = MC_JACK_MODE_COUNT, [MC_SETTING_JACK_2] = MC_JACK_MODE_COUNT
};

static bool read_settings(const char *path, uint8_t values[MC_SETTING_COUNT]) {
    uint8_t record[SETTINGS_HEADER + SETTINGS_MAX_FIELDS + 4 + 1];
    UINT size;
    if (f_open(&file, path, FA_READ) != FR_OK) return false;
    const FRESULT read = f_read(&file, record, sizeof(record), &size);
    f_close(&file);
    if (read != FR_OK || size < SETTINGS_HEADER + 4u ||
        memcmp(record, settings_magic, sizeof(settings_magic))) return false;
    const unsigned fields = record[4];
    if (fields > SETTINGS_MAX_FIELDS || size != SETTINGS_HEADER + fields + 4u ||
        read_le(record + size - 4u, 4) != crc32(record, size - 4u)) return false;
    for (unsigned i = 0; i < MC_SETTING_COUNT; ++i) {
        const uint8_t value = i < fields ? record[SETTINGS_HEADER + i] : 0;
        values[i] = value < setting_counts[i] ? value : 0;
    }
    return true;
}

/* Before the combined record, each setting had its own file and backup. */
static const char *const legacy_setting_name[MC_SETTING_COUNT] = {
    [MC_SETTING_CLOCK] = "MCLOCK", [MC_SETTING_TAP_LED] = "TAPLED", [MC_SETTING_TRACK_START] = "TRKSYNC",
    [MC_SETTING_WIRELESS] = "WIRELESS", [MC_SETTING_JACK_1] = "JACK1", [MC_SETTING_JACK_2] = "JACK2"
};

static void legacy_setting_path(char path[16], McSetting setting, const char *extension) {
    snprintf(path, 16, "%s.%s", legacy_setting_name[setting], extension);
}

static bool read_legacy_setting(const char *path, unsigned count, uint8_t *value) {
    uint8_t record[4];
    UINT size;
    if (f_open(&file, path, FA_READ) != FR_OK) return false;
    const FRESULT read = f_read(&file, record, sizeof(record), &size);
    f_close(&file);
    if (read != FR_OK || size != 3 || record[0] != 1 || record[1] >= count ||
        record[2] != (uint8_t)(0xa5u ^ record[0] ^ record[1])) return false;
    *value = record[1];
    return true;
}

static void read_legacy_settings(uint8_t values[MC_SETTING_COUNT]) {
    for (unsigned i = 0; i < MC_SETTING_COUNT; ++i) {
        char path[16], backup[16];
        legacy_setting_path(path, (McSetting)i, "BIN");
        legacy_setting_path(backup, (McSetting)i, "BAK");
        values[i] = 0;
        if (!read_legacy_setting(path, setting_counts[i], &values[i]))
            read_legacy_setting(backup, setting_counts[i], &values[i]);
    }
}

static void remove_legacy_settings(void) {
    for (unsigned i = 0; i < MC_SETTING_COUNT; ++i) {
        static const char *const extensions[] = {"BIN", "BAK", "TMP"};
        for (unsigned e = 0; e < 3; ++e) {
            char path[16];
            legacy_setting_path(path, (McSetting)i, extensions[e]);
            f_unlink(path);
        }
    }
}

static void load_setting_values(uint8_t values[MC_SETTING_COUNT]) {
    memset(values, 0, MC_SETTING_COUNT);
    if (!valid || read_settings(settings_path, values) || read_settings(settings_backup, values)) return;
    read_legacy_settings(values);
}

McSettings mc_storage_load_settings(void) {
    uint8_t values[MC_SETTING_COUNT];
    load_setting_values(values);
    return (McSettings){.clock_mode = (McClockMode)values[MC_SETTING_CLOCK],
                        .tap_led = (McTapLedMode)values[MC_SETTING_TAP_LED],
                        .track_start = (McTrackStart)values[MC_SETTING_TRACK_START],
                        .wireless = values[MC_SETTING_WIRELESS] != 0,
                        .jacks = {(McJackMode)values[MC_SETTING_JACK_1],
                                  (McJackMode)values[MC_SETTING_JACK_2]}};
}

bool mc_storage_save_setting(void *context, McSetting setting, unsigned value) {
    (void)context;
    if (!valid || (unsigned)setting >= MC_SETTING_COUNT || value >= setting_counts[setting]) return false;
    uint8_t record[SETTINGS_HEADER + MC_SETTING_COUNT + 4];
    memcpy(record, settings_magic, sizeof(settings_magic));
    record[4] = MC_SETTING_COUNT;
    load_setting_values(record + SETTINGS_HEADER);
    record[SETTINGS_HEADER + setting] = (uint8_t)value;
    write_le(record + sizeof(record) - 4u, 4, crc32(record, sizeof(record) - 4u));
    if (!write_file(settings_temp, record, sizeof(record)) ||
        !replace(settings_temp, settings_path, settings_backup)) return false;
    remove_legacy_settings();
    return mc_disk_sync();
}

bool mc_storage_save_track(void *context, unsigned number, const McTrack *track, uint32_t duration) {
    (void)context;
    const unsigned length = track->length;
    const McTrackRow *rows = track->rows;
    if (!valid || !number || number > MC_TRACKS || length >= MC_TRACK_ROWS || duration > 86400000u) return false;
    static char path[48], temp[48], backup[48], line[4 * MC_MIDI_MAX + 48];
    track_path(path, number, "txt");
    track_path(temp, number, "tmp");
    track_path(backup, number, "bak");
    if (f_open(&file, temp, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) return false;
    uint32_t last = 0;
    bool okay = true;
    for (unsigned i = 0; i < length && okay; ++i) {
        if (rows[i].at < last || rows[i].at > duration || !rows[i].size || rows[i].size > MC_MIDI_MAX) {
            okay = false;
            break;
        }
        int used = snprintf(line, sizeof(line), "[%u][0][2][%lu][MIDI]", i + 1u,
                            (unsigned long)(rows[i].at - last));
        const uint8_t *bytes = mc_track_bytes(track, i);
        for (unsigned j = 0; j < rows[i].size; ++j)
            used += snprintf(line + used, sizeof(line) - (unsigned)used, "[%02X]", bytes[j]);
        line[used++] = '\n';
        last = rows[i].at;
        okay = record_line(&file, line, (unsigned)used);
    }
    const int used = snprintf(line, sizeof(line), "[%u][0][2][%lu][TimeEngineEND]\n", length + 1u,
                              (unsigned long)(duration - last));
    if (okay) okay = record_line(&file, line, (unsigned)used);
    const FRESULT closed = f_close(&file);
    if (!okay || closed != FR_OK) return false;
    if (!replace(temp, path, backup)) return false;
    tracks[number] = 1;
    return true;
}
