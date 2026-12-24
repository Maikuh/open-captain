#include "hardware.h"

#include "pico/bootrom.h"
#include "hardware/watchdog.h"
#include "pico/stdlib.h"

#if CAPTAIN_RAM_TRIAL
#define MC_INSTALL_TYPE "RAM trial"
#else
#define MC_INSTALL_TYPE "installed"
#endif

static McController controller;
static uint32_t last_poll_us, max_poll_gap_us;

static void send(void *context, McPort port, const uint8_t *data, unsigned length) {
    (void)context;
    if (port == MC_USB) mc_usb_midi(data, length);
    else if (port == mc_view_midi_port(&controller.view)) mc_board_midi(&controller.view, data, length);
}

static bool midi_room(void *context, McPort port, unsigned length) {
    (void)context;
    return port == MC_USB ? mc_usb_midi_fits(length) : mc_board_midi_fits(length);
}

static void send_midi_panic(void *context) {
    (void)context;
    mc_usb_midi_panic();
    mc_board_midi_panic(&controller.view);
}

static void midi_diagnostics(void *context, uint32_t counters[MC_MIDI_PLATFORM_COUNTERS]) {
    (void)context;
    counters[0] = mc_usb_midi_dropped();
    counters[1] = mc_board_midi_dropped();
    counters[2] = mc_board_midi_overruns();
    counters[3] = max_poll_gap_us;
}

static bool calibration_requested(uint16_t keys, bool encoder_pressed) {
    return keys == MC_KEY_2 && encoder_pressed;
}

enum { WATCHDOG_MS = 4000 };

static void poll_performance(void) {
    watchdog_update();
    const uint32_t now = to_ms_since_boot(get_absolute_time());
    const uint32_t now_us = time_us_32();
    const uint32_t gap = now_us - last_poll_us;
    if (gap > max_poll_gap_us) max_poll_gap_us = gap;
    last_poll_us = now_us;
    mc_controller_clock_poll(&controller, now_us);
    mc_usb_poll(&controller);
    mc_board_poll(&controller, now);
    if (controller.view.setup_requested) return;
    mc_controller_poll(&controller, mc_board_keys(), now);
    /* Routine page-history writes can stall the CPU for a flash erase. */
    if (!mc_clock_outputs(controller.clock.mode)) mc_storage_poll(now);
    mc_display_poll();
}

typedef enum { SETUP_WAIT, SETUP_PLAY, SETUP_CALIBRATE } SetupAction;

static bool run_setup(McSetupScreen screen, bool allow_calibration) {
    mc_storage_hide_host_metadata();
    mc_storage_unmount();
    mc_display_setup(screen);
    mc_usb_init(true);
    SetupAction requested = SETUP_WAIT;
    bool ejected = false, released = false;
    uint32_t pressed_since = 0;
    for (;;) {
        mc_usb_poll(NULL);
        const bool safe_to_play = mc_usb_setup_ejected();
        if (ejected != safe_to_play) {
            ejected = safe_to_play;
            released = false;
            requested = SETUP_WAIT;
            mc_display_setup(ejected ? MC_SCREEN_EJECTED : screen);
        }
        mc_display_poll();
        if (ejected) {
            const uint16_t keys = mc_board_keys();
            SetupAction action = SETUP_WAIT;
            if ((keys & MC_BOARD_RESUME_KEY) || (MC_BOARD_JACKS && mc_board_encoder_pressed()))
                action = SETUP_PLAY;
            else if (allow_calibration && calibration_requested(keys, mc_board_encoder_pressed()))
                action = SETUP_CALIBRATE;
            if (action == SETUP_WAIT) {
                released = true;
                requested = SETUP_WAIT;
            } else if (released) {
                const uint32_t now = to_ms_since_boot(get_absolute_time());
                if (action != requested) {
                    pressed_since = now;
                    requested = action;
                } else if (now - pressed_since >= 700u) break;
            }
        }
        tight_loop_contents();
    }
    mc_usb_stop();
    mc_display_setup(MC_SCREEN_LOADING);
    return requested == SETUP_CALIBRATE;
}

#if !CAPTAIN_RAM_TRIAL
static void show_no_drive(void) {
    mc_display_setup(MC_SCREEN_NO_DRIVE);
    const uint32_t shown = to_ms_since_boot(get_absolute_time());
    while (to_ms_since_boot(get_absolute_time()) - shown < 4000u) mc_display_poll();
}

static void boot_setup(bool configured, uint16_t boot_keys) {
    if (!configured && (boot_keys & MC_BOARD_BACK_KEY)) {
        mc_display_setup(MC_SCREEN_FORMAT);
        const uint32_t start = to_ms_since_boot(get_absolute_time());
        while ((mc_board_keys() & (MC_KEY_1 | MC_BOARD_BACK_KEY)) == (MC_KEY_1 | MC_BOARD_BACK_KEY)) {
            mc_display_poll();
            if (to_ms_since_boot(get_absolute_time()) - start >= 2000) {
                configured = mc_storage_format();
                break;
            }
        }
    }
    if (configured) {
        run_setup(MC_SCREEN_USB_SETUP, false);
        return;
    }
    show_no_drive();
}

#else
static bool ram_setup(void) {
    if (!mc_storage_format()) {
        mc_display_setup(MC_SCREEN_SETUP_FAILED);
        for (;;) mc_display_poll();
    }
    return run_setup(MC_SCREEN_RAM_TRIAL, MC_BOARD_CALIBRATION && !MC_BOARD_JACKS);
}
#endif

static void play(bool configured, unsigned preferred_page, bool was_on_disk, bool calibrate) {
    McExpressionCalibration calibration[MC_EXPRESSION_INPUTS];
    mc_storage_load_calibration(calibration);
    if (MC_BOARD_CALIBRATION && calibrate) mc_calibration_run(calibration, configured, mc_display_poll);
    mc_board_prepare_play(calibration);
    mc_storage_init_pages();
    if (!MC_BOARD_SEGMENTED) mc_background_load();
    const unsigned page = preferred_page == MC_NO_PAGE ? mc_storage_recall_page() : preferred_page;
    const McPlatform platform = {
        .identity = CAPTAIN_DEVICE_LABEL ";" CAPTAIN_VERSION_TEXT ";" MC_INSTALL_TYPE,
        .active_keys = MC_BOARD_ACTIVE_KEYS,
        .menu_controls = MC_BOARD_MENU_CONTROLS,
        .back_key = MC_BOARD_BACK_KEY,
        .no_expression = !MC_BOARD_CALIBRATION,
        .jack_inputs = MC_BOARD_JACKS,
        .radio_available = !CAPTAIN_RAM_TRIAL,
        .has_page = mc_storage_page_exists, .load_page = mc_storage_load_page,
        .remember_page = mc_storage_remember_page,
        .save_setting = mc_storage_save_setting,
        .midi = send, .midi_room = midi_room, .midi_panic = send_midi_panic, .midi_diagnostics = midi_diagnostics, .hid = mc_usb_hid,
        .show = mc_board_show, .has_track = mc_storage_track_exists,
        .load_track = mc_storage_load_track, .save_track = mc_storage_save_track
    };
    const uint32_t local_beat_us = controller.clock.local_beat_us;
    const McSettings settings = mc_storage_load_settings();
    mc_controller_init(&controller, platform, page, mc_board_keys(),
                       to_ms_since_boot(get_absolute_time()));
    controller.clock.local_beat_us = local_beat_us;
    mc_controller_set_settings(&controller, settings);
    controller.encoder_pressed = mc_board_encoder_pressed();
    controller.view.setup_missing = !configured;
    if (configured && was_on_disk && !mc_storage_page_on_disk(page)) controller.view.page_error = true;
    if (!controller.view.page_error) mc_storage_remember_page(NULL, page);
    mc_controller_notify_page(&controller, mc_view_midi_port(&controller.view));
    mc_usb_init(false);
    last_poll_us = time_us_32();
    watchdog_enable(WATCHDOG_MS, true);
    for (;;) {
        poll_performance();
        if (controller.view.setup_requested) {
            if (mc_storage_flush()) {
                watchdog_disable();
                return;
            }
            controller.view.setup_requested = false;
            controller.view.setup_sync_failed = true;
            controller.dirty = true;
        }
        if (MC_BOARD_CALIBRATION && controller.view.calibration_open) {
            mc_expression_inputs_suspend();
            mc_calibration_run(calibration, configured, poll_performance);
            mc_expression_inputs_resume(&controller, calibration);
            mc_board_sync_encoder();
            mc_controller_close_calibration(&controller, mc_board_keys(), mc_board_encoder_pressed());
        }
        tight_loop_contents();
    }
}

int main(void) {
    mc_display_dark();
    mc_board_init();
    sleep_ms(30);
    const uint16_t boot_keys = mc_board_keys();
    const bool boot_encoder = mc_board_encoder_pressed();
    mc_display_init();
    const bool bootsel = MC_BOARD_JACKS ? boot_encoder : (boot_keys & MC_KEY_1) && boot_encoder;
    if (!MC_BOARD_COMPACT && bootsel) {
        mc_display_bootsel();
        reset_usb_boot(0, 0);
    }
    mc_display_splash();

#if CAPTAIN_RAM_TRIAL
    bool calibrate = ram_setup();
    bool configured = mc_storage_mount();
#else
    bool configured = mc_storage_mount();
    if (boot_keys & MC_KEY_1) {
        boot_setup(configured, boot_keys);
        configured = mc_storage_mount();
    } else if (!configured) {
        show_no_drive();
    }
    bool calibrate = calibration_requested(boot_keys, boot_encoder);
#endif
    unsigned preferred_page = MC_NO_PAGE;
    bool was_on_disk = false;
    for (;;) {
        play(configured, preferred_page, was_on_disk, calibrate);
        preferred_page = controller.view.page_index;
        was_on_disk = mc_storage_page_on_disk(preferred_page);
        calibrate = false;
        mc_board_enter_setup();
        mc_usb_stop();
        run_setup(MC_SCREEN_USB_SETUP, false);
        configured = mc_storage_mount();
    }
}
