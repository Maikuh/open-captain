#include "hardware.h"

#include "hardware/gpio.h"
#include "hardware/uart.h"
#include "pico/time.h"

#include <string.h>

enum {
    DISPLAY_TX = 4, DISPLAY_RX = 5, DISPLAY_BAUD = 9600,
    FRAME_REPEATS = 3, FRAME_INTERVAL_MS = 40, DECIMAL_POINT = 0x80
};

static uint8_t frame[5] = {0xa5, 0, 0, 0, 0x5a};
static unsigned repeats_left;
static uint32_t last_tx_ms;

static uint32_t now_ms(void) { return to_ms_since_boot(get_absolute_time()); }

static uint8_t glyph(char letter) {
    static const uint8_t digits[] = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
    if (letter >= '0' && letter <= '9') return digits[letter - '0'];
    switch (letter) {
        case '-': return 0x40;
        case 'A': return 0x77;
        case 'B': case 'b': return 0x7c;
        case 'C': return 0x39;
        case 'D': case 'd': return 0x5e;
        case 'E': return 0x79;
        case 'F': return 0x71;
        case 'G': return 0x7d;
        case 'H': return 0x76;
        case 'I': return 0x06;
        case 'L': return 0x38;
        case 'n': return 0x54;
        case 'O': return 0x3f;
        case 'o': return 0x5c;
        case 'P': return 0x73;
        case 'r': return 0x50;
        case 'S': return 0x6d;
        case 't': return 0x78;
        case 'U': return 0x3e;
        case 'Y': return 0x6e;
        default: return 0;
    }
}

static void show(const char text[3], bool first_dot) {
    const uint8_t segments[] = {
        (uint8_t)(glyph(text[0]) | (first_dot ? DECIMAL_POINT : 0)), glyph(text[1]), glyph(text[2])
    };
    if (!memcmp(frame + 1, segments, sizeof(segments))) return;
    memcpy(frame + 1, segments, sizeof(segments));
    repeats_left = FRAME_REPEATS;
}

static void number(unsigned value, char prefix) {
    if (value >= (prefix ? 100u : 1000u)) {
        show("HI-", false);
        return;
    }
    const char text[] = {
        prefix ? prefix : (char)('0' + value / 100u),
        (char)('0' + value / 10u % 10u), (char)('0' + value % 10u)
    };
    show(text, false);
}

void mc_display_dark(void) {}
void mc_display_splash(void) {}

void mc_display_init(void) {
    uart_init(uart1, DISPLAY_BAUD);
    gpio_set_function(DISPLAY_TX, GPIO_FUNC_UART);
    gpio_set_function(DISPLAY_RX, GPIO_FUNC_UART);
    last_tx_ms = now_ms() - FRAME_INTERVAL_MS;
}

void mc_display_poll(void) {
    const uint32_t now = now_ms();
    if (!repeats_left || now - last_tx_ms < FRAME_INTERVAL_MS || !uart_is_writable(uart1)) return;
    uart_write_blocking(uart1, frame, sizeof(frame));
    last_tx_ms = now;
    --repeats_left;
}

void mc_display_setup(McSetupScreen screen) {
    static const char labels[][4] = {
        [MC_SCREEN_USB_SETUP] = "USb", [MC_SCREEN_RAM_TRIAL] = "USb", [MC_SCREEN_EJECTED] = "rdY",
        [MC_SCREEN_LOADING] = "---", [MC_SCREEN_FORMAT] = "For", [MC_SCREEN_NO_DRIVE] = "Err",
        [MC_SCREEN_SETUP_FAILED] = "Err", [MC_SCREEN_BOOTSEL] = "bOt",
    };
    show(labels[screen], false);
}

void mc_display_view(const McView *view) {
    static const char menu[][4] = {
        [MC_MENU_PAGE_PICKER] = "PAG", [MC_MENU_EXP_CALIBRATION] = "CAL", [MC_MENU_USB_SETUP] = "USb",
        [MC_MENU_MIDI_CLOCK] = "CLo", [MC_MENU_TAP_LED] = "LEd", [MC_MENU_TRACK_START] = "trC",
        [MC_MENU_WIRELESS] = "rF ", [MC_MENU_TRACK_TAKE] = "UnS",
    };
    static const char clock[][4] = {
        [MC_CLOCK_OFF] = "OFF", [MC_CLOCK_SEND_USB] = "SUb", [MC_CLOCK_SEND_DIN] = "Sdn",
        [MC_CLOCK_SEND_BOTH] = "ALL", [MC_CLOCK_FOLLOW_USB] = "FUb", [MC_CLOCK_FOLLOW_DIN] = "Fdn",
    };
    static const char tap[][4] = {[MC_TAP_LED_DIM] = "LO ", [MC_TAP_LED_OFF] = "OFF"};
    static const char track[][4] = {
        [MC_TRACK_START_IMMEDIATE] = "InS", [MC_TRACK_START_NEXT_BEAT] = "bEt",
        [MC_TRACK_LOOP_1_BAR] = "L-1", [MC_TRACK_LOOP_2_BARS] = "L-2", [MC_TRACK_LOOP_4_BARS] = "L-4"
    };
    static const char wireless[][4] = {"OFF", "On "};
    static const char (*const options[])[4] = {
        [MC_SETTING_CLOCK] = clock, [MC_SETTING_TAP_LED] = tap, [MC_SETTING_TRACK_START] = track,
        [MC_SETTING_WIRELESS] = wireless
    };

    if (view->setting_open && view->menu_item == MC_MENU_TRACK_TAKE) {
        if (view->setting_choice) show("dEL", false);
        else if (mc_clock_outputs(view->settings.clock_mode)) show("CLo", false);
        else show(view->setting_save_failed ? "Err" : "SAv", false);
    } else if (view->setting_open) {
        const McSetting setting = mc_menu_setting(view->menu_item);
        show(view->setting_save_failed ? "Err" : options[setting][view->setting_choice], false);
    } else if (view->picker_open) {
        if (view->picker_valid) number(view->picker_slot, 'P');
        else show("Err", false);
    } else if (view->menu_open) {
        const bool usb_setup = view->menu_item == MC_MENU_USB_SETUP;
        if (usb_setup && (view->setup_missing || view->setup_sync_failed)) show("Err", false);
        else if (usb_setup && (view->track_state != MC_TRACK_IDLE || view->track_unsaved)) show("bSY", false);
        else show(menu[view->menu_item], false);
    } else if (view->tuner_active) {
        const char note[] = {view->tuner[0], ' ', ' '};
        show(note, view->tuner[1] == '#');
    } else if (view->page_error || view->setup_missing) {
        show("Err", false);
    } else if (view->track_unsaved) {
        show("UnS", false);
    } else if (view->track_state == MC_TRACK_ARMED ||
               (view->track_fixed && view->track_state == MC_TRACK_RECORDING)) {
        show(view->track_state == MC_TRACK_ARMED ? "ArM" : "rEC", false);
    } else if (view->bpm) {
        number(view->bpm, 0);
    } else if (view->has_program) {
        number(view->program, 0);
    } else {
        number(view->page_index, 'P');
    }
}
