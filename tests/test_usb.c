#include "hardware.h"
#include "pico/time.h"
#include "pico/unique_id.h"
#include "tusb.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>

static bool mounted, suspended, midi_reading, hid_reading;
static uint32_t now;
static uint8_t packets[256][4];
static unsigned packet_count, report_count;
static uint8_t last_keyboard[8];

absolute_time_t get_absolute_time(void) { return now; }
uint32_t to_ms_since_boot(absolute_time_t time) { return (uint32_t)time; }
void sleep_ms(uint32_t ms) { now += ms; }
void pico_get_unique_board_id_string(char *text, unsigned size) { snprintf(text, size, "TEST"); }
bool tusb_init(void) { return true; }
void tud_task(void) {}
bool tud_disconnect(void) { return true; }
bool tud_deinit(uint8_t port) { return port == 0; }
bool tud_mounted(void) { return mounted; }
bool tud_suspended(void) { return suspended; }
bool tud_midi_mounted(void) { return mounted; }
uint32_t tud_midi_stream_read(void *buffer, uint32_t size) { (void)buffer; (void)size; return 0; }
bool tud_midi_packet_write(const uint8_t packet[4]) {
    if (!midi_reading) return false;
    assert(packet_count < sizeof(packets) / sizeof(packets[0]));
    memcpy(packets[packet_count++], packet, 4);
    return true;
}
bool tud_hid_ready(void) { return hid_reading; }
bool tud_hid_report(uint8_t id, const void *report, uint16_t size) {
    if (id == 1) {
        assert(size == sizeof(last_keyboard));
        memcpy(last_keyboard, report, size);
    }
    ++report_count;
    return true;
}
bool tud_msc_set_sense(uint8_t lun, uint8_t key, uint8_t code, uint8_t qualifier) {
    (void)lun; (void)key; (void)code; (void)qualifier;
    return true;
}
static bool disk_syncs = true;
unsigned mc_disk_blocks(void) { return 128; }
bool mc_disk_read(unsigned lba, unsigned offset, void *data, unsigned length) {
    (void)lba; (void)offset; (void)data; (void)length;
    return true;
}
bool mc_disk_write(unsigned lba, unsigned offset, const void *data, unsigned length) {
    (void)lba; (void)offset; (void)data; (void)length;
    return true;
}
bool mc_board_midi_fits(unsigned bytes) { (void)bytes; return true; }
bool mc_disk_sync(void) { return disk_syncs; }

static void start(bool setup) {
    mounted = midi_reading = hid_reading = true;
    suspended = false;
    packet_count = report_count = 0;
    mc_usb_init(setup);
}

static void poll(unsigned count) {
    while (count--) mc_usb_poll(NULL);
}

static void test_suspended_host_gets_no_stale_midi(void) {
    const uint8_t note[] = {0x90, 60, 127}, after[] = {0xb0, 7, 1};
    start(false);
    midi_reading = false;
    mc_usb_midi(note, sizeof(note));
    suspended = true;
    tud_suspend_cb(false);
    mc_usb_midi(note, sizeof(note));
    mc_usb_midi_panic();
    suspended = false;
    midi_reading = true;
    poll(1);
    assert(!packet_count);
    mc_usb_midi(after, sizeof(after));
    poll(1);
    assert(packet_count == 1 && !memcmp(packets[0] + 1, after, sizeof(after)));
}

static void test_midi_waits_for_a_slow_host(void) {
    start(false);
    midi_reading = false;
    for (uint8_t i = 0; i < 100; ++i) mc_usb_midi((const uint8_t[]){0xb0, 7, i}, 3);
    poll(2);
    assert(!packet_count);
    midi_reading = true;
    poll(1);
    assert(packet_count == 100 && packets[0][3] == 0 && packets[99][3] == 99);
}

static void test_stalled_hid_releases_keys(void) {
    enum { KEY = 4 };
    const uint8_t key[9] = {0, 0, 0, KEY};
    start(false);
    assert(mc_usb_hid(NULL, MC_HID_PRESS, key, sizeof(key)));
    poll(4);
    assert(last_keyboard[2] == KEY);
    hid_reading = false;
    unsigned accepted = 0;
    while (mc_usb_hid(NULL, MC_HID_SEND, key, sizeof(key))) assert(++accepted < 100);
    assert(mc_usb_hid(NULL, MC_HID_RELEASE, key, sizeof(key)) == false);
    now += 250;
    assert(mc_usb_hid(NULL, MC_HID_RELEASE, key, sizeof(key)));
    hid_reading = true;
    poll(100);
    assert(!last_keyboard[2]);
}

static void test_setup_eject(void) {
    start(true);
    assert(!mc_usb_setup_ejected());
    disk_syncs = false;
    assert(!tud_msc_start_stop_cb(0, 0, false, true) && !mc_usb_setup_ejected());
    disk_syncs = true;
    assert(tud_msc_start_stop_cb(0, 0, false, true) && mc_usb_setup_ejected());
    start(true);
    suspended = true;
    now += 2999;
    assert(!mc_usb_setup_ejected());
    now += 1;
    assert(mc_usb_setup_ejected());
}

int main(void) {
    test_suspended_host_gets_no_stale_midi();
    test_midi_waits_for_a_slow_host();
    test_stalled_hid_releases_keys();
    test_setup_eject();
    puts("USB checks passed");
    return 0;
}
