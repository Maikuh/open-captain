#ifndef CAPTAIN_TEST_TUSB_H
#define CAPTAIN_TEST_TUSB_H

#include <stdbool.h>
#include <stdint.h>

#define CFG_TUD_ENDPOINT0_SIZE 64
#define TUSB_DESC_DEVICE 1
#define TUSB_DESC_STRING 3
#define SCSI_SENSE_NOT_READY 2
#define SCSI_SENSE_MEDIUM_ERROR 3
#define SCSI_SENSE_ILLEGAL_REQUEST 5
/* The tests do not enumerate, so descriptors only need to compile. */
#define TUD_HID_REPORT_DESC_KEYBOARD(...) 0
#define TUD_HID_REPORT_DESC_MOUSE(...) 0
#define TUD_HID_REPORT_DESC_CONSUMER(...) 0
#define TUD_CONFIG_DESCRIPTOR(...) 0
#define TUD_MIDI_DESCRIPTOR(...) 0
#define TUD_HID_DESCRIPTOR(...) 0
#define TUD_MSC_DESCRIPTOR(...) 0

typedef struct {
    uint8_t bLength, bDescriptorType, bMaxPacketSize0, iManufacturer, iProduct, iSerialNumber, bNumConfigurations;
    uint16_t bcdUSB, idVendor, idProduct, bcdDevice;
} tusb_desc_device_t;
typedef enum { HID_REPORT_TYPE_INPUT = 1 } hid_report_type_t;

bool tusb_init(void);
void tud_task(void);
bool tud_disconnect(void);
bool tud_deinit(uint8_t port);
bool tud_mounted(void);
bool tud_suspended(void);
bool tud_midi_mounted(void);
uint32_t tud_midi_stream_read(void *buffer, uint32_t size);
bool tud_midi_packet_write(const uint8_t packet[4]);
bool tud_hid_ready(void);
bool tud_hid_report(uint8_t id, const void *report, uint16_t size);
bool tud_msc_set_sense(uint8_t lun, uint8_t key, uint8_t code, uint8_t qualifier);

void tud_mount_cb(void);
void tud_umount_cb(void);
void tud_suspend_cb(bool remote_wakeup);
bool tud_msc_start_stop_cb(uint8_t lun, uint8_t condition, bool start, bool eject);

#endif
