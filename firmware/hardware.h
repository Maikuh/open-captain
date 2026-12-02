#ifndef CAPTAIN_HARDWARE_H
#define CAPTAIN_HARDWARE_H

#include "captain/controller.h"

void mc_board_init(void);
uint16_t mc_board_keys(void);
void mc_board_poll(McController *mc, uint32_t now);
void mc_board_midi(const uint8_t *data, unsigned length);
void mc_board_show(void *context, const McView *view);

void mc_display_init(void);
void mc_display_view(const McView *view);
void mc_display_setup(const char *title, const char *detail);
void mc_display_poll(void);

void mc_usb_init(bool setup);
void mc_usb_stop(void);
void mc_usb_poll(McController *mc);
void mc_usb_midi(const uint8_t *bytes, unsigned length);
bool mc_usb_hid(void *context, McHidOp op, const uint8_t *data, unsigned length);

bool mc_storage_mount(void);
bool mc_storage_format(void);
void mc_storage_unmount(void);
void mc_storage_init_pages(void);
bool mc_storage_page_exists(void *context, unsigned page);
bool mc_storage_load_page(void *context, unsigned page, McPage *target);
void mc_storage_remember_page(void *context, unsigned page);
unsigned mc_storage_recall_page(void);
void mc_storage_poll(uint32_t now);
bool mc_storage_track_exists(void *context, unsigned track);
bool mc_storage_load_track(void *context, unsigned track, McTrackRow *rows, unsigned *length);
bool mc_storage_save_track(void *context, unsigned track, const McTrackRow *rows,
                           unsigned length, uint32_t duration);
#define MC_DISK_BLOCK_SIZE 512u
unsigned mc_disk_blocks(void);
bool mc_disk_read(unsigned lba, unsigned offset, void *data, unsigned length);
bool mc_disk_write(unsigned lba, unsigned offset, const void *data, unsigned length);
bool mc_disk_sync(void);

#endif
