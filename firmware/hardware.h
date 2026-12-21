#ifndef CAPTAIN_HARDWARE_H
#define CAPTAIN_HARDWARE_H

#include "captain/controller.h"
#include "captain/expression.h"

#include "board_profile.h"

void mc_board_init(void);
uint16_t mc_board_keys(void);
bool mc_board_encoder_pressed(void);
/* Detents turned since the last call. */
int mc_board_encoder_step(void);
void mc_board_prepare_play(const McExpressionCalibration calibration[MC_EXPRESSION_INPUTS]);
void mc_board_enter_setup(void);
void mc_board_sync_encoder(void);
void mc_board_poll(McController *mc, uint32_t now);
void mc_board_midi(const McView *view, const uint8_t *data, unsigned length);
void mc_board_midi_panic(const McView *view);
bool mc_board_midi_fits(unsigned bytes);
uint32_t mc_board_midi_dropped(void);
uint32_t mc_board_midi_overruns(void);
void mc_board_show(void *context, const McView *view);

void mc_expression_inputs_init(void);
void mc_expression_inputs_prepare(const McExpressionCalibration calibration[MC_EXPRESSION_INPUTS]);
void mc_expression_inputs_suspend(void);
void mc_expression_inputs_resume(McController *mc,
                                 const McExpressionCalibration calibration[MC_EXPRESSION_INPUTS]);
void mc_expression_inputs_poll(McController *mc, uint32_t now);
uint16_t mc_board_expression_raw(unsigned input);
/* A negative pin disables the input until it is routed again. */
void mc_expression_inputs_route(unsigned input, int pin);
bool mc_expression_inputs_routed(unsigned input);

void mc_jacks_apply(const McJackMode modes[MC_JACKS]);
uint16_t mc_jacks_keys(void);

#define MC_BACKGROUND_SIZE 240u
/* Reads BACKGROUND.BMP from the mounted setup volume. Without a usable image there is no background. */
void mc_background_load(void);
bool mc_background_available(void);
bool mc_background_row(unsigned y, uint16_t colors[MC_BACKGROUND_SIZE]);

void mc_display_dark(void);
void mc_display_init(void);
void mc_display_splash(void);
void mc_display_view(const McView *view);
typedef enum {
    MC_SCREEN_USB_SETUP, MC_SCREEN_RAM_TRIAL, MC_SCREEN_EJECTED, MC_SCREEN_LOADING,
    MC_SCREEN_FORMAT, MC_SCREEN_NO_DRIVE, MC_SCREEN_SETUP_FAILED, MC_SCREEN_BOOTSEL
} McSetupScreen;
void mc_display_setup(McSetupScreen screen);
void mc_display_bootsel(void);
void mc_display_calibration(const char *title, const char *prompt, const char *controls);
void mc_display_poll(void);
void mc_calibration_run(McExpressionCalibration calibration[MC_EXPRESSION_INPUTS], bool writable,
                        void (*service)(void));

void mc_usb_init(bool setup);
void mc_usb_stop(void);
bool mc_usb_setup_ejected(void);
void mc_usb_poll(McController *mc);
void mc_usb_midi(const uint8_t *bytes, unsigned length);
void mc_usb_midi_panic(void);
bool mc_usb_midi_fits(unsigned bytes);
uint32_t mc_usb_midi_dropped(void);
bool mc_usb_hid(void *context, McHidOp op, const uint8_t *data, unsigned length);

bool mc_storage_mount(void);
bool mc_storage_format(void);
void mc_storage_unmount(void);
void mc_storage_hide_host_metadata(void);
void mc_storage_init_pages(void);
bool mc_storage_page_on_disk(unsigned page);
bool mc_storage_page_exists(void *context, unsigned page);
bool mc_storage_load_page(void *context, unsigned page, McPage *target);
void mc_storage_remember_page(void *context, unsigned page);
unsigned mc_storage_recall_page(void);
void mc_storage_poll(uint32_t now);
bool mc_storage_flush(void);
void mc_storage_load_calibration(McExpressionCalibration calibration[MC_EXPRESSION_INPUTS]);
bool mc_storage_save_calibration(const McExpressionCalibration calibration[MC_EXPRESSION_INPUTS]);
McSettings mc_storage_load_settings(void);
bool mc_storage_save_setting(void *context, McSetting setting, unsigned value);
bool mc_storage_track_exists(void *context, unsigned track);
bool mc_storage_load_track(void *context, unsigned number, McTrack *track);
bool mc_storage_save_track(void *context, unsigned number, const McTrack *track, uint32_t duration);
#define MC_DISK_BLOCK_SIZE 512u
unsigned mc_disk_blocks(void);
bool mc_disk_read(unsigned lba, unsigned offset, void *data, unsigned length);
bool mc_disk_write(unsigned lba, unsigned offset, const void *data, unsigned length);
bool mc_disk_sync(void);
/* Page history outside the FAT volume. Load returns -1 when nothing is stored. */
int mc_disk_state_load(void);
bool mc_disk_state_store(uint8_t page);

#endif
