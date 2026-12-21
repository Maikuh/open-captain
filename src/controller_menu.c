#include "controller_internal.h"

#include <stdio.h>

static void picker_preview(McController *mc, unsigned slot) {
    const McPage *page = mc->view.page;
    mc->view.picker_slot = (uint8_t)slot;
    mc->view.picker_valid = true;
    if (slot != mc->view.page_index) {
        McPage *candidate = &mc->pages[mc->page_slot ^ 1u];
        mc->view.picker_valid = mc->platform.load_page &&
            mc->platform.load_page(mc->platform.context, slot, candidate);
        page = candidate;
    }
    snprintf(mc->view.picker_name, sizeof(mc->view.picker_name), "%s",
             mc->view.picker_valid ? page->name : "Invalid page");
    mc->dirty = true;
}

void ctl_open_menu(McController *mc) {
    if (mc->view.menu_open || mc->view.picker_open || mc->view.calibration_open) return;
    mc->view.menu_open = true;
    mc->view.menu_item = MC_MENU_PAGE_PICKER;
    mc->view.setup_sync_failed = false;
    ctl_disarm_keys(mc);
    mc->dirty = true;
}

void ctl_picker_open(McController *mc) {
    if (mc->view.picker_open || mc->view.calibration_open || mc->view.setting_open) return;
    mc->view.picker_open = true;
    ctl_disarm_keys(mc);
    picker_preview(mc, mc->view.page_index);
}

static void picker_close(McController *mc) {
    mc->view.picker_open = false;
    ctl_disarm_keys(mc);
    mc->dirty = true;
}

void mc_controller_toggle_menu(McController *mc) {
    if (mc->view.calibration_open || mc->view.setup_requested) return;
    if (!mc->view.menu_open && !mc->view.picker_open) {
        ctl_open_menu(mc);
    } else {
        mc->view.menu_open = mc->view.setting_open = mc->view.picker_open = false;
        ctl_disarm_keys(mc);
        mc->dirty = true;
    }
}

static bool menu_control(McController *mc, int delta, bool click);

static void menu_back(McController *mc) {
    if (mc->view.picker_open) picker_close(mc);
    else if (mc->view.setting_open) mc->view.setting_open = false;
    else mc->view.menu_open = false;
    ctl_disarm_keys(mc);
    mc->dirty = true;
}

void ctl_menu_switch(McController *mc, uint16_t key) {
    const McMenuControls controls = mc->view.menu_controls;
    if (controls == MC_MENU_ENCODER_ONLY) return;
    const uint16_t back = controls == MC_MENU_ENCODER ? mc->platform.back_key :
                          controls == MC_MENU_FOUR_SWITCH ? MC_KEY_B : MC_KEY_2;
    if (key == back) {
        menu_back(mc);
    } else if (controls == MC_MENU_FOUR_SWITCH) {
        if (key == MC_KEY_1) menu_control(mc, -1, false);
        if (key == MC_KEY_2) menu_control(mc, 1, false);
        if (key == MC_KEY_A) menu_control(mc, 0, true);
    }
}

void ctl_menu_tap_hold(McController *mc, uint32_t duration) {
    enum { SELECT_MS = 700, BACK_MS = 2000 };
    if (duration >= BACK_MS) menu_back(mc);
    else if (duration >= SELECT_MS) menu_control(mc, 0, true);
    else menu_control(mc, 1, false);
}

unsigned mc_view_menu_count(const McView *view) {
    return MC_MENU_COUNT - !view->radio_available - view->no_expression - !view->track_unsaved -
           (view->jack_inputs ? 0u : MC_JACKS);
}

bool mc_view_menu_has_item(const McView *view, McMenuItem item) {
    if (item == MC_MENU_EXP_CALIBRATION) return !view->no_expression;
    if (item == MC_MENU_WIRELESS) return view->radio_available;
    if (item == MC_MENU_TRACK_TAKE) return view->track_unsaved;
    if (item == MC_MENU_JACK_1 || item == MC_MENU_JACK_2) return view->jack_inputs;
    return item < MC_MENU_COUNT;
}

unsigned mc_view_menu_position(const McView *view) {
    unsigned position = 0;
    for (unsigned i = 0; i < (unsigned)view->menu_item && i < MC_MENU_COUNT; ++i)
        position += mc_view_menu_has_item(view, (McMenuItem)i);
    return position;
}

/* Centres the selection so the window scrolls the same way in both directions. */
unsigned mc_view_menu_first_row(const McView *view, unsigned rows) {
    const unsigned count = mc_view_menu_count(view);
    if (count <= rows) return 0;
    const unsigned position = mc_view_menu_position(view);
    const unsigned first = position > rows / 2u ? position - rows / 2u : 0;
    return first < count - rows ? first : count - rows;
}

McPort mc_view_midi_port(const McView *view) {
    return view->settings.wireless ? MC_RADIO : MC_DIN;
}

McSetting mc_menu_setting(McMenuItem item) {
    switch (item) {
        case MC_MENU_MIDI_CLOCK: return MC_SETTING_CLOCK;
        case MC_MENU_TAP_LED: return MC_SETTING_TAP_LED;
        case MC_MENU_TRACK_START: return MC_SETTING_TRACK_START;
        case MC_MENU_WIRELESS: return MC_SETTING_WIRELESS;
        case MC_MENU_JACK_1: return MC_SETTING_JACK_1;
        case MC_MENU_JACK_2: return MC_SETTING_JACK_2;
        default: return MC_SETTING_COUNT;
    }
}

unsigned mc_setting_value(McSettings settings, McSetting setting) {
    switch (setting) {
        case MC_SETTING_CLOCK: return (unsigned)settings.clock_mode;
        case MC_SETTING_TAP_LED: return (unsigned)settings.tap_led;
        case MC_SETTING_TRACK_START: return (unsigned)settings.track_start;
        case MC_SETTING_WIRELESS: return settings.wireless;
        case MC_SETTING_JACK_1: return (unsigned)settings.jacks[0];
        case MC_SETTING_JACK_2: return (unsigned)settings.jacks[1];
        default: return 0;
    }
}

unsigned mc_setting_choices(McSetting setting) {
    static const uint8_t choices[MC_SETTING_COUNT] = { [MC_SETTING_CLOCK] = MC_CLOCK_MODE_COUNT,
        [MC_SETTING_TAP_LED] = MC_TAP_LED_MODE_COUNT, [MC_SETTING_TRACK_START] = MC_TRACK_START_MODE_COUNT,
        [MC_SETTING_WIRELESS] = 2, [MC_SETTING_JACK_1] = MC_JACK_MODE_COUNT,
        [MC_SETTING_JACK_2] = MC_JACK_MODE_COUNT };
    return (unsigned)setting < MC_SETTING_COUNT ? choices[setting] : 0;
}

static void edit_setting(McController *mc, McSetting setting, int delta, bool click) {
    const unsigned count = mc_setting_choices(setting);
    if (!count) return;
    if (delta) {
        const unsigned step = delta > 0 ? 1u : count - 1u;
        mc->view.setting_choice = (mc->view.setting_choice + step) % count;
        mc->view.setting_save_failed = false;
        mc->dirty = true;
    }
    if (!click) return;

    const unsigned choice = mc->view.setting_choice;
    McSettings next = mc->view.settings;
    if (choice != mc_setting_value(next, setting)) {
        if (!mc->view.setup_missing && mc->platform.save_setting &&
            !mc->platform.save_setting(mc->platform.context, setting, choice)) {
            mc->view.setting_save_failed = mc->dirty = true;
            return;
        }
        switch (setting) {
            case MC_SETTING_CLOCK: next.clock_mode = (McClockMode)choice; break;
            case MC_SETTING_TAP_LED: next.tap_led = (McTapLedMode)choice; break;
            case MC_SETTING_TRACK_START: next.track_start = (McTrackStart)choice; break;
            case MC_SETTING_WIRELESS: next.wireless = choice != 0; break;
            case MC_SETTING_JACK_1: next.jacks[0] = (McJackMode)choice; break;
            case MC_SETTING_JACK_2: next.jacks[1] = (McJackMode)choice; break;
            default: return;
        }
        mc_controller_set_settings(mc, next);
    }
    mc->view.setting_open = mc->view.menu_open = false;
    mc->dirty = true;
}

static bool menu_control(McController *mc, int delta, bool click) {
    if (mc->view.setting_open) {
        if (mc->view.menu_item == MC_MENU_TRACK_TAKE) {
            if (delta) {
                mc->view.setting_choice ^= 1u;
                mc->view.setting_save_failed = false;
                mc->dirty = true;
            }
            if (click) {
                const bool discard = mc->view.setting_choice != 0;
                if (discard || ctl_write_take(mc)) {
                    mc->view.track_unsaved = false;
                    mc->view.setting_open = mc->view.menu_open = false;
                    snprintf(mc->view.action, sizeof(mc->view.action), "%s",
                             discard ? "Take discarded" : "Track saved");
                } else mc->view.setting_save_failed = true;
                mc->dirty = true;
            }
        } else edit_setting(mc, mc_menu_setting(mc->view.menu_item), delta, click);
        return true;
    }
    if (mc->view.picker_open) {
        if (delta) {
            const McValueOp direction = delta > 0 ? MC_INC : MC_DEC;
            const unsigned slot = mc_page_target(mc->view.picker_slot, direction, 0,
                                                 mc->platform.has_page, mc->platform.context);
            if (slot != MC_NO_PAGE) picker_preview(mc, slot);
        }
        if (click && mc->view.picker_valid) {
            mc->view.menu_open = false;
            picker_close(mc);
            if (mc->view.picker_slot != mc->view.page_index)
                ctl_request_page(mc, MC_SET, mc->view.picker_slot);
        }
        return true;
    }
    if (mc->view.menu_open) {
        if (delta) {
            const unsigned step = delta > 0 ? 1u : MC_MENU_COUNT - 1u;
            do {
                mc->view.menu_item = (McMenuItem)((mc->view.menu_item + step) % MC_MENU_COUNT);
            } while (!mc_view_menu_has_item(&mc->view, mc->view.menu_item));
            mc->view.setup_sync_failed = false;
            mc->dirty = true;
        }
        if (!click) return true;
        const McSetting setting = mc_menu_setting(mc->view.menu_item);
        if (mc->view.menu_item == MC_MENU_PAGE_PICKER) {
            ctl_picker_open(mc);
        } else if (mc->view.menu_item == MC_MENU_EXP_CALIBRATION) {
            mc->view.menu_open = false;
            mc->view.calibration_open = true;
            mc->dirty = true;
        } else if (mc->view.menu_item == MC_MENU_USB_SETUP &&
                   !mc->view.setup_missing && mc->view.track_state == MC_TRACK_IDLE &&
                   !mc->view.track_unsaved) {
            mc->view.setup_requested = true;
        } else if (mc->view.menu_item == MC_MENU_TRACK_TAKE) {
            mc->view.setting_open = mc->dirty = true;
            mc->view.setting_choice = 0;
            mc->view.setting_save_failed = false;
        } else if (setting != MC_SETTING_COUNT) {
            mc->view.setting_open = true;
            mc->view.setting_choice = mc_setting_value(mc->view.settings, setting);
            mc->view.setting_save_failed = false;
            mc->dirty = true;
        }
        return true;
    }
    return false;
}

/* Without a back switch, a press in a menu selects on release and goes back once held. */
static bool encoder_only_click(McController *mc, bool pressed) {
    enum { BACK_MS = 700 };
    const bool in_menu = mc->view.menu_open || mc->view.picker_open;
    if (pressed && !mc->encoder_pressed) {
        mc->encoder_down_at = mc->now;
        mc->encoder_consumed = !in_menu;
        return !in_menu;
    }
    if (mc->encoder_consumed) return false;
    if (pressed) {
        if (in_menu && mc->now - mc->encoder_down_at >= BACK_MS) {
            mc->encoder_consumed = true;
            menu_back(mc);
        }
        return false;
    }
    if (!mc->encoder_pressed) return false;
    mc->encoder_consumed = true;
    return in_menu;
}

void mc_controller_encoder(McController *mc, int delta, bool pressed) {
    const bool click = mc->view.menu_controls == MC_MENU_ENCODER_ONLY ? encoder_only_click(mc, pressed) :
                       pressed && !mc->encoder_pressed;
    mc->encoder_pressed = pressed;
    if (mc->view.calibration_open || menu_control(mc, delta, click)) return;
    const McPage *page = mc->view.page;
    if (click && !page->encoder_press_midi) {
        ctl_open_menu(mc);
        return;
    }
    if (delta && page->encoder_ch) {
        mc->encoder_value = (uint8_t)clamp(mc->encoder_value + delta, 0, 127);
        ctl_cc_out(mc, page->encoder_ch, page->encoder_cc, mc->encoder_value);
    }
    if (click && page->encoder_ch) {
        mc->encoder_toggle = !mc->encoder_toggle;
        ctl_cc_out(mc, page->encoder_ch, page->encoder_toggle, mc->encoder_toggle ? 127 : 0);
    }
}
