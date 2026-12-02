#include "hardware.h"

#include "hardware/gpio.h"
#include "pico/bootrom.h"
#include "pico/stdlib.h"

enum { KEY_1 = 1u << 0, KEY_E = 1u << 9 };
static McController controller;

static void send(void *context, McPort port, const uint8_t *data, unsigned length) {
    (void)context;
    if (port == MC_USB) mc_usb_midi(data, length);
    else if (port == (controller.view.page->wireless ? MC_RADIO : MC_DIN)) mc_board_midi(data, length);
}

#if !CAPTAIN_RAM_TRIAL
static void setup(bool configured, uint16_t boot_keys) {
    if (!configured && (boot_keys & KEY_E)) {
        mc_display_setup("Initialize drive", "Hold 1 and E to confirm");
        const uint32_t start = to_ms_since_boot(get_absolute_time());
        while ((mc_board_keys() & (KEY_1 | KEY_E)) == (KEY_1 | KEY_E)) {
            mc_display_poll();
            if (to_ms_since_boot(get_absolute_time()) - start >= 2000) {
                configured = mc_storage_format();
                break;
            }
        }
    }
    if (configured) {
        mc_storage_unmount();
        mc_display_setup("USB setup", "Eject drive before power cycling");
        mc_usb_init(true);
    } else {
        mc_display_setup("No setup drive", "Power on holding 1 and E for 2 s");
    }
    for (;;) {
        if (configured) mc_usb_poll(NULL);
        mc_display_poll();
        tight_loop_contents();
    }
}

#else
static void ram_setup(void) {
    if (!mc_storage_format()) {
        mc_display_setup("Setup failed", "Power cycle to return to stock");
        for (;;) mc_display_poll();
    }
    mc_storage_unmount();
    mc_display_setup("RAM trial", "Eject drive, then hold E to play");
    mc_usb_init(true);
    bool released = false, timer_set = false;
    uint32_t pressed_since = 0;
    for (;;) {
        mc_usb_poll(NULL);
        mc_display_poll();
        if (!(mc_board_keys() & KEY_E)) {
            released = true;
            timer_set = false;
        } else if (released) {
            const uint32_t now = to_ms_since_boot(get_absolute_time());
            if (!timer_set) {
                pressed_since = now;
                timer_set = true;
            } else if (now - pressed_since >= 700u && mc_disk_sync()) break;
        }
    }
    mc_usb_stop();
    mc_display_setup("SuperMode", "Loading RAM preset");
    sleep_ms(100);
}
#endif

int main(void) {
    mc_board_init();
    sleep_ms(30);
    const uint16_t boot_keys = mc_board_keys();
    if ((boot_keys & KEY_1) && !gpio_get(0)) reset_usb_boot(0, 0);
    mc_display_init();

#if CAPTAIN_RAM_TRIAL
    ram_setup();
    const bool configured = mc_storage_mount();
#else
    const bool configured = mc_storage_mount();
    if (boot_keys & KEY_1) setup(configured, boot_keys);
#endif
    mc_storage_init_pages();
    const unsigned page = mc_storage_recall_page();
    const McPlatform platform = {
        .has_page = mc_storage_page_exists, .load_page = mc_storage_load_page,
        .remember_page = mc_storage_remember_page,
        .midi = send, .hid = mc_usb_hid,
        .show = mc_board_show, .has_track = mc_storage_track_exists,
        .load_track = mc_storage_load_track, .save_track = mc_storage_save_track
    };
    mc_controller_init(&controller, platform, page, mc_board_keys(),
                       to_ms_since_boot(get_absolute_time()));
    controller.view.setup_missing = !configured;
    if (!controller.view.page_error) mc_storage_remember_page(NULL, page);
    mc_usb_init(false);
    for (;;) {
        const uint32_t now = to_ms_since_boot(get_absolute_time());
        mc_usb_poll(&controller);
        mc_board_poll(&controller, now);
        mc_controller_poll(&controller, mc_board_keys(), now);
        mc_storage_poll(now);
        mc_display_poll();
        tight_loop_contents();
    }
}
