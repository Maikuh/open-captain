#include "hardware.h"

#include "pico/time.h"
#include "pico/unique_id.h"
#include "tusb.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

enum { KEYBOARD = 1, MOUSE = 2, CONSUMER = 3, HID_QUEUE = 64 };
enum { HOST_ABSENT_MS = 3000, HID_STALL_MS = 250, DISK_IDLE_SYNC_MS = 300 };
enum { MIDI_QUEUE = 128 + MC_PANIC_MESSAGES + MC_RELEASE_RESERVE };
static bool setup_mode, storage_ejected, reset_midi_input, midi_announced;
static uint32_t host_seen_ms, hid_progress_ms, disk_written_ms;
static uint8_t midi_packets[MIDI_QUEUE * 4];
static McMidiQueue midi_tx = {.data = midi_packets, .capacity = MIDI_QUEUE, .stride = 4};
static uint8_t held_keys[6], held_mods, held_mouse, held_consumer;
static char serial[2 * PICO_UNIQUE_BOARD_ID_SIZE_BYTES + 1];

typedef struct { uint8_t id, size, data[8]; } Report;
static Report reports[HID_QUEUE];
static unsigned report_read, report_write;

static tusb_desc_device_t device = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = CAPTAIN_USB_VID,
    .idProduct = CAPTAIN_USB_PID,
    .bcdDevice = 0x0100,
    .iManufacturer = 1,
    .iProduct = 2,
    .iSerialNumber = 3,
    .bNumConfigurations = 1
};

static const uint8_t hid_descriptor[] = {
    TUD_HID_REPORT_DESC_KEYBOARD(HID_REPORT_ID(KEYBOARD)),
    TUD_HID_REPORT_DESC_MOUSE(HID_REPORT_ID(MOUSE)),
    TUD_HID_REPORT_DESC_CONSUMER(HID_REPORT_ID(CONSUMER))
};

static const uint8_t performance_descriptor[] = {
    TUD_CONFIG_DESCRIPTOR(1, 3, 0, TUD_CONFIG_DESC_LEN + TUD_MIDI_DESC_LEN + TUD_HID_DESC_LEN, 0, 100),
    TUD_MIDI_DESCRIPTOR(0, 4, 0x01, 0x81, 64),
    TUD_HID_DESCRIPTOR(2, 5, HID_ITF_PROTOCOL_NONE, sizeof(hid_descriptor), 0x82, 16, 5)
};

static const uint8_t setup_descriptor[] = {
    TUD_CONFIG_DESCRIPTOR(1, 1, 0, TUD_CONFIG_DESC_LEN + TUD_MSC_DESC_LEN, 0, 100),
    TUD_MSC_DESCRIPTOR(0, 6, 0x01, 0x81, 64)
};

static void reset_performance_io(void) {
    reset_midi_input = true;
    midi_announced = false;
    mc_midi_queue_clear(&midi_tx);
    report_read = report_write = 0;
    held_mods = held_mouse = held_consumer = 0;
    memset(held_keys, 0, sizeof(held_keys));
}

void mc_usb_init(bool setup) {
    setup_mode = setup;
    reset_performance_io();
    device.bcdDevice = setup ? 0x0201 : 0x0200;
    storage_ejected = false;
    host_seen_ms = to_ms_since_boot(get_absolute_time());
    pico_get_unique_board_id_string(serial, sizeof(serial));
    tusb_init();
}

void mc_usb_stop(void) {
    tud_disconnect();
    tud_deinit(0);
    /* Let the host see the detach before reconnecting with different interfaces. */
    sleep_ms(150);
}

/* Boards force VBUS detect on, so unplugging on battery looks like a suspend. */
bool mc_usb_setup_ejected(void) {
    if (!setup_mode) return false;
    if (storage_ejected) return true;
    const uint32_t now = to_ms_since_boot(get_absolute_time());
    if (tud_mounted() && !tud_suspended()) host_seen_ms = now;
    return now - host_seen_ms >= HOST_ABSENT_MS && mc_disk_sync();
}

uint8_t const *tud_descriptor_device_cb(void) { return (const uint8_t *)&device; }
uint8_t const *tud_descriptor_configuration_cb(uint8_t index) {
    (void)index;
    return setup_mode ? setup_descriptor : performance_descriptor;
}
uint8_t const *tud_hid_descriptor_report_cb(uint8_t instance) {
    (void)instance;
    return hid_descriptor;
}

uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t lang) {
    (void)lang;
    static uint16_t reply[32];
    const char *strings[] = {NULL, "Open Captain", setup_mode ? "Open Captain Setup" : "Open Captain",
                             serial, "MIDI", "Footswitch HID", "Configuration"};
    if (!index) {
        reply[0] = (TUSB_DESC_STRING << 8) | 4;
        reply[1] = 0x0409;
    } else {
        if (index >= sizeof(strings) / sizeof(strings[0])) return NULL;
        unsigned length = (unsigned)strlen(strings[index]);
        if (length > sizeof(reply) / sizeof(reply[0]) - 1u) length = sizeof(reply) / sizeof(reply[0]) - 1u;
        for (unsigned i = 0; i < length; ++i) reply[i + 1] = (uint8_t)strings[index][i];
        reply[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2u + length * 2u));
    }
    return reply;
}

uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t id, hid_report_type_t type,
                              uint8_t *buffer, uint16_t requested) {
    (void)instance; (void)id; (void)type; (void)buffer; (void)requested;
    return 0;
}

void tud_hid_set_report_cb(uint8_t instance, uint8_t id, hid_report_type_t type,
                           const uint8_t *data, uint16_t size) {
    (void)instance; (void)id; (void)type; (void)data; (void)size;
}

static void report(uint8_t id, const uint8_t *data, unsigned size) {
    Report *slot = &reports[report_write];
    slot->id = id;
    slot->size = (uint8_t)size;
    memcpy(slot->data, data, size);
    report_write = (report_write + 1u) % HID_QUEUE;
}

static void keyboard(uint8_t mods, const uint8_t keys[6]) {
    uint8_t bytes[8] = {mods, 0};
    memcpy(bytes + 2, keys, 6);
    report(KEYBOARD, bytes, sizeof(bytes));
}

static void mouse(uint8_t buttons) {
    const uint8_t bytes[5] = {buttons};
    report(MOUSE, bytes, sizeof(bytes));
}

static void consumer(uint8_t usage) {
    const uint8_t bytes[] = {usage, 0};
    report(CONSUMER, bytes, sizeof(bytes));
}

static void merge(uint8_t keys[6], const uint8_t incoming[6], bool release) {
    for (unsigned i = 0; i < 6 && incoming[i]; ++i) {
        unsigned j = 0;
        while (j < 6 && keys[j] != incoming[i]) ++j;
        if (j < 6 && release) keys[j] = 0;
        if (j == 6 && !release) {
            for (j = 0; j < 6; ++j) {
                if (keys[j]) continue;
                keys[j] = incoming[i];
                break;
            }
        }
    }
}

static unsigned hid_room(void) {
    unsigned room = (report_read + HID_QUEUE - report_write - 1u) % HID_QUEUE;
    if (room == HID_QUEUE - 1u) hid_progress_ms = to_ms_since_boot(get_absolute_time());
    /* A host that stops polling HID must not hold up the MIDI jobs queued behind it. Keep one
       report per device with the held state, so dropped releases cannot leave keys stuck. */
    else if (to_ms_since_boot(get_absolute_time()) - hid_progress_ms >= HID_STALL_MS) {
        report_read = report_write;
        keyboard(held_mods, held_keys);
        mouse(held_mouse);
        consumer(held_consumer);
        hid_progress_ms = to_ms_since_boot(get_absolute_time());
        room = (report_read + HID_QUEUE - report_write - 1u) % HID_QUEUE;
    }
    return room;
}

bool mc_usb_hid(void *context, McHidOp op, const uint8_t *data, unsigned length) {
    (void)context;
    if (!tud_mounted() || tud_suspended() || setup_mode) return true;
    const unsigned room = hid_room();
    if (op == MC_HID_TEXT) {
        if (room < length * 2u) return false;
        for (unsigned i = 0; i < length; ++i) {
            const unsigned char letter = data[i];
            uint8_t keys[6];
            memcpy(keys, held_keys, sizeof(keys));
            const uint8_t usage[6] = {(uint8_t)(tolower(letter) - 'a' + 4)};
            merge(keys, usage, false);
            keyboard((uint8_t)(held_mods | (isupper(letter) ? 2u : 0u)), keys);
            keyboard(held_mods, held_keys);
        }
        return true;
    }
    if (length != 9) return true;
    if (room < 6) return false;
    const bool release = op == MC_HID_RELEASE;
    const bool transient = op == MC_HID_SEND;
    if (data[0] || data[3]) {
        uint8_t keys[6];
        memcpy(keys, held_keys, sizeof(keys));
        merge(keys, data + 3, release);
        const uint8_t mods = release ? (uint8_t)(held_mods & ~data[0]) : (uint8_t)(held_mods | data[0]);
        keyboard(mods, keys);
        if (transient) keyboard(held_mods, held_keys);
        else {
            held_mods = mods;
            memcpy(held_keys, keys, sizeof(keys));
        }
    }
    if (data[1]) {
        const uint8_t buttons = release ? (uint8_t)(held_mouse & ~data[1]) : (uint8_t)(held_mouse | data[1]);
        mouse(buttons);
        if (transient) mouse(held_mouse);
        else held_mouse = buttons;
    }
    if (data[2]) {
        const uint8_t usage = release ? 0 : data[2];
        consumer(usage);
        if (transient) consumer(held_consumer);
        else held_consumer = usage;
    }
    return true;
}

/* A sleeping host reads nothing, and would act on queued messages when it wakes. */
void tud_suspend_cb(bool remote_wakeup) {
    (void)remote_wakeup;
    mc_midi_queue_clear(&midi_tx);
}

void mc_usb_midi(const uint8_t *bytes, unsigned length) {
    if (setup_mode || !tud_midi_mounted() || tud_suspended()) return;
    uint8_t packets[MC_USB_PACKET_MAX][4];
    const unsigned count = mc_midi_usb_packets(bytes, length, packets);
    if (count) mc_midi_queue_send(&midi_tx, &packets, count, mc_midi_is_release(bytes, length));
}

void mc_usb_midi_panic(void) {
    if (!setup_mode && tud_midi_mounted() && !tud_suspended()) mc_midi_queue_panic(&midi_tx);
}

bool mc_usb_midi_fits(unsigned bytes) { return mc_midi_queue_fits(&midi_tx, (bytes + 2u) / 3u); }
uint32_t mc_usb_midi_dropped(void) { return midi_tx.dropped; }

void tud_umount_cb(void) {
    reset_performance_io();
    if (setup_mode) mc_disk_sync();
}

void tud_mount_cb(void) {
    if (setup_mode) storage_ejected = false;
}

void mc_usb_poll(McController *mc) {
    tud_task();
    if (setup_mode) {
        if (to_ms_since_boot(get_absolute_time()) - disk_written_ms >= DISK_IDLE_SYNC_MS) mc_disk_sync();
        return;
    }
    if (mc && reset_midi_input) {
        mc_controller_midi_reset(mc, MC_USB);
        reset_midi_input = false;
    }
    if (mc && !midi_announced && tud_midi_mounted()) {
        mc_controller_notify_page(mc, MC_USB);
        midi_announced = true;
    }
    uint8_t rx[64];
    for (unsigned chunk = 0; mc && chunk < 4; ++chunk) {
        /* DIN is far slower than USB. Leaving data unread makes the host wait during a long SysEx. */
        if (mc->midi_rx[MC_USB].exclusive && mc->view.page->through &&
            !mc_board_midi_fits(2u * MC_MIDI_MAX)) break;
        const unsigned size = tud_midi_stream_read(rx, sizeof(rx));
        for (unsigned i = 0; i < size; ++i) mc_controller_midi(mc, MC_USB, rx[i]);
        if (size < sizeof(rx)) break;
    }
    const uint8_t *next;
    while (tud_midi_mounted() && (next = mc_midi_queue_front(&midi_tx)) && tud_midi_packet_write(next))
        mc_midi_queue_pop(&midi_tx);
    if (midi_tx.panic_pending) mc_midi_queue_panic(&midi_tx);
    if (report_read != report_write && tud_hid_ready()) {
        const Report *next = &reports[report_read];
        if (tud_hid_report(next->id, next->data, next->size)) {
            report_read = (report_read + 1u) % HID_QUEUE;
            hid_progress_ms = to_ms_since_boot(get_absolute_time());
        }
    }
}

void tud_msc_inquiry_cb(uint8_t lun, uint8_t vendor[8], uint8_t product[16], uint8_t revision[4]) {
    (void)lun;
    memcpy(vendor, "OpenCapt", 8);
    memcpy(product, "Controller Setup", 16);
    memcpy(revision, "0.1 ", 4);
}

bool tud_msc_test_unit_ready_cb(uint8_t lun) {
    if (setup_mode && !lun && !storage_ejected && mc_disk_blocks()) return true;
    tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x3a, 0);
    return false;
}

void tud_msc_capacity_cb(uint8_t lun, uint32_t *blocks, uint16_t *size) {
    *blocks = tud_msc_test_unit_ready_cb(lun) ? mc_disk_blocks() : 0;
    *size = MC_DISK_BLOCK_SIZE;
}

bool tud_msc_start_stop_cb(uint8_t lun, uint8_t condition, bool start, bool eject) {
    (void)condition;
    if (!setup_mode || lun) return false;
    if (eject) {
        if (!start && !mc_disk_sync()) return false;
        storage_ejected = !start;
    }
    return true;
}

int32_t tud_msc_read10_cb(uint8_t lun, uint32_t lba, uint32_t offset, void *data, uint32_t length) {
    if (tud_msc_test_unit_ready_cb(lun) && mc_disk_read(lba, offset, data, length)) return (int32_t)length;
    tud_msc_set_sense(lun, SCSI_SENSE_MEDIUM_ERROR, 0x11, 0);
    return -1;
}

int32_t tud_msc_write10_cb(uint8_t lun, uint32_t lba, uint32_t offset,
                          uint8_t *data, uint32_t length) {
    /* Batch chunks of one flash sector; sector changes, eject and idle sync it. */
    if (tud_msc_test_unit_ready_cb(lun) && mc_disk_write(lba, offset, data, length)) {
        disk_written_ms = to_ms_since_boot(get_absolute_time());
        return (int32_t)length;
    }
    tud_msc_set_sense(lun, SCSI_SENSE_MEDIUM_ERROR, 0x0c, 0);
    return -1;
}

int32_t tud_msc_scsi_cb(uint8_t lun, const uint8_t command[16], void *buffer, uint16_t capacity) {
    (void)buffer; (void)capacity;
    if (command[0] == 0x35) return mc_disk_sync() ? 0 : -1; /* SYNCHRONIZE CACHE (10) */
    tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x20, 0);
    return -1;
}
