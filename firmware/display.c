#include "hardware.h"

#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/pwm.h"
#include "hardware/spi.h"
#include "pico/stdlib.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

enum { WIDTH = 240, HEIGHT = 240, ROW_OFFSET = 80, ROWS = 4 };
enum { EXP_LEFT = 16, EXP_WIDTH = 208, EXP_TOP = 210, EXP_HEIGHT = 8 };
enum { BAT_LEFT = 16, BAT_TOP = 220, BAT_WIDTH = 12, BAT_HEIGHT = 8, BAT_SCALE = 2 };
enum { BAT_FILL_LEFT = BAT_LEFT + 3, BAT_FILL_WIDTH = 14 };
enum { BAT_EMPTY_MV = 2000, BAT_FULL_MV = 3000 };
enum { TFT_PWM = 8, TFT_DC = 12, TFT_CS = 13, TFT_CLK = 14, TFT_MOSI = 15 };
enum { PANEL_SETTLE_MS = 100, BACKLIGHT_FADE_MS = 50, PWM_STEPS_PER_PERCENT = 100 };

typedef struct { uint16_t background, text, secondary, accent, divider, warning; } Palette;
static const Palette palettes[] = {
    [MC_THEME_CLASSIC] = {
        .background = 0x0842, .text = 0xffff, .secondary = 0xbdd7,
        .accent = 0x36ff, .divider = 0x226c, .warning = 0xf986
    },
    [MC_THEME_AMBER] = {
        .background = 0x1041, .text = 0xffda, .secondary = 0xd5f0,
        .accent = 0xfde6, .divider = 0x7288, .warning = 0xfb2c
    }
};
typedef struct { char text[38]; unsigned x, y, scale; uint16_t ink; } Text;
typedef struct {
    Text lines[12];
    unsigned count;
    int cents;
    uint16_t held_keys;
    uint8_t expression_percent, battery_fill;
    bool background, tuner, expression_bar, battery_icon, charging;
    McDisplayTheme theme;
} Frame;

static Frame requested, drawing;
static unsigned current_row = HEIGHT;
static unsigned backlight_target = 70 * PWM_STEPS_PER_PERCENT;
static unsigned backlight_duty = UINT16_MAX;
static uint32_t panel_on_ms;
static enum { PANEL_LOADING, PANEL_STARTING, PANEL_READY } panel_state;
static uint8_t rows[ROWS * WIDTH * 2];
static uint32_t strip_hash[HEIGHT / ROWS];
static int strip_dma = -1;
static bool strip_sending;

static void finish_strip(void) {
    if (!strip_sending) return;
    dma_channel_wait_for_finish_blocking((unsigned)strip_dma);
    while (spi_is_busy(spi1)) tight_loop_contents();
    while (spi_is_readable(spi1)) (void)spi_get_hw(spi1)->dr;
    spi_get_hw(spi1)->icr = SPI_SSPICR_RORIC_BITS;
    gpio_put(TFT_CS, 1);
    strip_sending = false;
}

/* DMA the strip so the MIDI loop does not wait for about 0.5 ms of SPI per poll. */
static void send_strip(void) {
    if (strip_dma < 0) {
        strip_dma = dma_claim_unused_channel(true);
        dma_channel_config config = dma_channel_get_default_config((unsigned)strip_dma);
        channel_config_set_transfer_data_size(&config, DMA_SIZE_8);
        channel_config_set_dreq(&config, spi_get_dreq(spi1, true));
        dma_channel_configure((unsigned)strip_dma, &config, &spi_get_hw(spi1)->dr, rows, 0, false);
    }
    gpio_put(TFT_CS, 0);
    dma_channel_transfer_from_buffer_now((unsigned)strip_dma, rows, sizeof(rows));
    strip_sending = true;
}

static uint32_t hash_rows(void) {
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < sizeof(rows); ++i) hash = (hash ^ rows[i]) * 16777619u;
    return hash;
}

static void command(uint8_t code, const uint8_t *data, unsigned size) {
    finish_strip();
    gpio_put(TFT_CS, 0);
    gpio_put(TFT_DC, 0);
    spi_write_blocking(spi1, &code, 1);
    gpio_put(TFT_DC, 1);
    if (size) spi_write_blocking(spi1, data, size);
    gpio_put(TFT_CS, 1);
}

static void set_backlight_duty(unsigned duty) {
    if (duty == backlight_duty) return;
    pwm_set_gpio_level(TFT_PWM, (uint16_t)duty);
    backlight_duty = duty;
}

static void poll_backlight(void) {
    if (panel_state != PANEL_STARTING) return;
    const uint32_t elapsed = to_ms_since_boot(get_absolute_time()) - panel_on_ms;
    if (elapsed < PANEL_SETTLE_MS) return;
    const uint32_t fade = elapsed - PANEL_SETTLE_MS;
    if (fade >= BACKLIGHT_FADE_MS) {
        panel_state = PANEL_READY;
        set_backlight_duty(backlight_target);
    } else {
        set_backlight_duty(backlight_target * fade / BACKLIGHT_FADE_MS);
    }
}

/* Called first at boot: the backlight shows the blank panel until this pin is driven low. */
void mc_display_dark(void) {
    gpio_init(TFT_PWM);
    gpio_put(TFT_PWM, 0);
    gpio_set_dir(TFT_PWM, GPIO_OUT);
}

void mc_display_init(void) {
    mc_display_dark();
    const unsigned slice = pwm_gpio_to_slice_num(TFT_PWM);
    pwm_set_wrap(slice, 9999);
    set_backlight_duty(0);
    pwm_set_enabled(slice, true);
    gpio_set_function(TFT_PWM, GPIO_FUNC_PWM);

    spi_init(spi1, 32000000);
    gpio_set_function(TFT_CLK, GPIO_FUNC_SPI);
    gpio_set_function(TFT_MOSI, GPIO_FUNC_SPI);
    gpio_init(TFT_DC);
    gpio_set_dir(TFT_DC, GPIO_OUT);
    gpio_init(TFT_CS);
    gpio_put(TFT_CS, 1);
    gpio_set_dir(TFT_CS, GPIO_OUT);

    command(0x01, NULL, 0);
    sleep_ms(150);
    command(0x11, NULL, 0);
    sleep_ms(120);
    command(0x3a, (const uint8_t[]){0x55}, 1);
    command(0x36, (const uint8_t[]){0xc0}, 1);
    command(0x21, NULL, 0);
    command(0x13, NULL, 0);
    command(0x28, NULL, 0); /* Keep scanout blank while loading the first image. */
}

/* Each glyph uses seven 5-bit row masks. */
static const uint8_t alphabet[][7] = {
    {14,17,17,31,17,17,17}, {30,17,17,30,17,17,30}, {14,17,16,16,16,17,14},
    {30,17,17,17,17,17,30}, {31,16,16,30,16,16,31}, {31,16,16,30,16,16,16},
    {14,17,16,23,17,17,15}, {17,17,17,31,17,17,17}, {14,4,4,4,4,4,14},
    {7,2,2,2,18,18,12}, {17,18,20,24,20,18,17}, {16,16,16,16,16,16,31},
    {17,27,21,21,17,17,17}, {17,25,21,19,17,17,17}, {14,17,17,17,17,17,14},
    {30,17,17,30,16,16,16}, {14,17,17,17,21,18,13}, {30,17,17,30,20,18,17},
    {15,16,16,14,1,1,30}, {31,4,4,4,4,4,4}, {17,17,17,17,17,17,14},
    {17,17,17,17,17,10,4}, {17,17,17,21,21,21,10}, {17,17,10,4,10,17,17},
    {17,17,10,4,4,4,4}, {31,1,2,4,8,16,31}
};
static const uint8_t digits[][7] = {
    {14,17,19,21,25,17,14}, {4,12,4,4,4,4,14}, {14,17,1,2,4,8,31},
    {30,1,1,14,1,1,30}, {2,6,10,18,31,2,2}, {31,16,16,30,1,1,30},
    {14,16,16,30,17,17,14}, {31,1,2,4,8,8,8}, {14,17,17,14,17,17,14},
    {14,17,17,15,1,1,14}
};

static unsigned glyph_row(unsigned char c, unsigned row) {
    c = (unsigned char)toupper(c);
    if (c >= 'A' && c <= 'Z') return alphabet[c - 'A'][row];
    if (c >= '0' && c <= '9') return digits[c - '0'][row];
    switch (c) {
        case '-': return row == 3 ? 14 : 0;
        case '_': return row == 6 ? 31 : 0;
        case '+': return row == 3 ? 14 : row == 2 || row == 4 ? 4 : 0;
        case '<': return ((const uint8_t[]){1, 2, 4, 8, 4, 2, 1})[row];
        case '>': return ((const uint8_t[]){16, 8, 4, 2, 4, 8, 16})[row];
        case '.': return row >= 5 ? 6 : 0;
        case ':': return row == 2 || row == 4 ? 4 : 0;
        case '/': return 1u << (row * 5u / 7u);
        case '#': return row == 2 || row == 4 ? 31 : 10;
        case '%': return ((const uint8_t[]){17, 18, 2, 4, 8, 9, 17})[row];
        case ' ': return 0;
        case '!': return row != 5 ? 4 : 0;
        case '&': return ((const uint8_t[]){12, 18, 20, 8, 21, 18, 13})[row];
        case '\'': return row < 2 ? 4 : 0;
        case '(': return ((const uint8_t[]){2, 4, 8, 8, 8, 4, 2})[row];
        case ')': return ((const uint8_t[]){8, 4, 2, 2, 2, 4, 8})[row];
        default: return ((const uint8_t[]){14, 17, 1, 2, 4, 0, 4})[row];
    }
}

/* The font is ASCII only: accented Latin letters lose their accents and any other
   character, in UTF-8 or a legacy single-byte encoding, shows as one '?'. */
static void fold_text(char *out, size_t size, const char *text) {
    static const char latin[] = "AAAAAAACEEEEIIIIDNOOOOOXOUUUUYTSAAAAAAACEEEEIIIIDNOOOOO/OUUUUYTY";
    size_t used = 0;
    for (const unsigned char *c = (const unsigned char *)text; *c && used + 1 < size;) {
        unsigned code = *c++;
        if (code >= 0xc0 && code < 0xf8 && (*c & 0xc0u) == 0x80) {
            const unsigned extra = code >= 0xf0 ? 3 : code >= 0xe0 ? 2 : 1;
            code &= 0x3fu >> extra;
            for (unsigned i = 0; i < extra && (*c & 0xc0u) == 0x80; ++i) code = code << 6 | (*c++ & 0x3fu);
        }
        out[used++] = code < 0x80 ? (char)code : code >= 0xc0 && code <= 0xff ? latin[code - 0xc0] : '?';
    }
    out[used] = 0;
}

static void line(Frame *frame, unsigned y, unsigned scale, uint16_t ink, const char *text) {
    if (!*text || frame->count == sizeof(frame->lines) / sizeof(frame->lines[0])) return;
    Text *item = &frame->lines[frame->count++];
    const unsigned fit = (WIDTH - 16u) / (6u * scale);
    char folded[sizeof(item->text)];
    fold_text(folded, sizeof(folded), text);
    snprintf(item->text, sizeof(item->text), "%.*s", (int)fit, folded);
    item->x = (WIDTH - ((unsigned)strlen(item->text) * 6u - 1u) * scale) / 2u;
    item->y = y;
    item->scale = scale;
    item->ink = ink;
}

static void fitted_line(Frame *frame, unsigned center_y, unsigned max_scale, uint16_t ink,
                        const char *text) {
    char folded[sizeof(((Text *)0)->text)];
    fold_text(folded, sizeof(folded), text);
    const size_t length = strlen(folded);
    if (!length) return;
    unsigned scale = (WIDTH - 16u) / (6u * length);
    if (!scale) scale = 1;
    else if (scale > max_scale) scale = max_scale;
    line(frame, center_y - 7u * scale / 2u, scale, ink, text);
}

void mc_display_view(const McView *view) {
    static const char *const items[MC_MENU_COUNT] = {
        [MC_MENU_PAGE_PICKER] = "Page Picker",
        [MC_MENU_EXP_CALIBRATION] = "Exp Calibration",
        [MC_MENU_JACK_1] = "CH1 Jack",
        [MC_MENU_JACK_2] = "CH2 Jack",
        [MC_MENU_USB_SETUP] = "USB Setup",
        [MC_MENU_MIDI_CLOCK] = "MIDI Clock",
        [MC_MENU_TAP_LED] = "Tap LED",
        [MC_MENU_TRACK_START] = "Track Start",
        [MC_MENU_WIRELESS] = "Wireless MIDI",
        [MC_MENU_TRACK_TAKE] = "Unsaved Take"
    };
    Frame frame;
    memset(&frame, 0, sizeof(frame));
    const McPage *page = view->page;
    const bool footswitch_menu = view->menu_controls == MC_MENU_FOUR_SWITCH;
    const bool encoder_only = view->menu_controls == MC_MENU_ENCODER_ONLY;
    frame.theme = page->display_theme;
    const Palette *palette = &palettes[frame.theme];
    char data[40];
    if (view->setting_open && view->menu_item == MC_MENU_TRACK_TAKE) {
        fitted_line(&frame, 30, 3, palette->accent, "Unsaved Take");
        snprintf(data, sizeof(data), "Track %u", view->track);
        fitted_line(&frame, 65, 2, palette->secondary, data);
        fitted_line(&frame, 99, 4, palette->text, view->setting_choice ? "Discard" : "Save");
        const bool blocked = !view->setting_choice && mc_clock_outputs(view->settings.clock_mode);
        fitted_line(&frame, 153, 2, palette->warning, blocked ? "Set clock to Off or Follow" :
                    view->setting_save_failed ? "Could not save take" : "");
        fitted_line(&frame, 179, 2, palette->accent,
                    footswitch_menu ? "1 / 2 to choose" : "Turn knob to choose");
        fitted_line(&frame, 209, 2, palette->secondary,
                    footswitch_menu ? "A apply  B back" :
                    encoder_only ? "Push to apply  hold back" : "Push to apply  " MC_BOARD_BACK_LABEL " back");
    } else if (view->setting_open && mc_menu_setting(view->menu_item) < MC_SETTING_COUNT) {
        static const char *const modes[MC_CLOCK_MODE_COUNT] = {
            [MC_CLOCK_OFF] = "Off", [MC_CLOCK_SEND_USB] = "Send USB",
            [MC_CLOCK_SEND_DIN] = "Send DIN", [MC_CLOCK_SEND_BOTH] = "Send USB + DIN",
            [MC_CLOCK_FOLLOW_USB] = "Follow USB", [MC_CLOCK_FOLLOW_DIN] = "Follow DIN"
        };
        static const char *const radio_modes[MC_CLOCK_MODE_COUNT] = {
            "Off", "Send USB", "Send Wireless", "Send USB + Wireless", "Follow USB", "Follow Wireless"
        };
        static const char *const tap_modes[MC_TAP_LED_MODE_COUNT] = {"Dim", "Off"};
        static const char *const track_modes[MC_TRACK_START_MODE_COUNT] = {
            "Immediate", "Next beat", "Loop 1 bar", "Loop 2 bars", "Loop 4 bars"
        };
        static const char *const wireless_modes[] = {"Off", "On"};
        static const char *const jack_modes[MC_JACK_MODE_COUNT] = {
            [MC_JACK_SWITCH] = "Switch", [MC_JACK_DUAL_SWITCH] = "Dual switch",
            [MC_JACK_EXPRESSION] = "Expression", [MC_JACK_EXPRESSION_REVERSED] = "Exp reversed"
        };
        static const char *const *const setting_options[MC_SETTING_COUNT] = {
            [MC_SETTING_CLOCK] = modes, [MC_SETTING_TAP_LED] = tap_modes, [MC_SETTING_TRACK_START] = track_modes,
            [MC_SETTING_WIRELESS] = wireless_modes, [MC_SETTING_JACK_1] = jack_modes,
            [MC_SETTING_JACK_2] = jack_modes
        };
        const McSetting setting = mc_menu_setting(view->menu_item);
        const char *const *options = setting == MC_SETTING_CLOCK && view->settings.wireless ?
                                     radio_modes : setting_options[setting];
        const unsigned current = mc_setting_value(view->settings, setting);
        fitted_line(&frame, 30, 3, palette->accent, items[view->menu_item]);
        if (setting == MC_SETTING_TAP_LED) fitted_line(&frame, 65, 2, palette->secondary, "Between beats");
        if (setting == MC_SETTING_TRACK_START) fitted_line(&frame, 65, 2, palette->secondary, "Time Engine");
        if (setting == MC_SETTING_WIRELESS) {
            snprintf(data, sizeof(data), "Pair ID %u", page->wireless_id);
            fitted_line(&frame, 65, 2, palette->secondary, data);
        }
        fitted_line(&frame, 99, 4, palette->text, options[view->setting_choice]);
        snprintf(data, sizeof(data), "Current: %s", options[current]);
        fitted_line(&frame, 136, 2, palette->secondary, data);
        if (setting == MC_SETTING_WIRELESS)
            fitted_line(&frame, 158, 2, palette->secondary, "Gold / Blue only");
        if (setting == MC_SETTING_JACK_1 || setting == MC_SETTING_JACK_2)
            fitted_line(&frame, 158, 2, palette->secondary, "Match the plugged pedal");
        if (view->setting_save_failed) {
            fitted_line(&frame, 179, 2, palette->warning, "Could not save setting");
        } else if (view->setup_missing) {
            fitted_line(&frame, 179, 2, palette->warning, "Session only");
        } else {
            fitted_line(&frame, 179, 2, palette->accent,
                        footswitch_menu ? "1 / 2 to choose" : "Turn knob to choose");
        }
        fitted_line(&frame, 209, 2, palette->secondary,
                    footswitch_menu ? "A apply  B back" :
                    encoder_only ? "Push to apply  hold back" : "Push to apply  " MC_BOARD_BACK_LABEL " back");
    } else if (view->picker_open) {
        fitted_line(&frame, 30, 3, palette->accent, "Page Picker");
        snprintf(data, sizeof(data), "Page %02u%s", view->picker_slot,
                 view->picker_slot == view->page_index ? " Current" : "");
        fitted_line(&frame, 73, 2, palette->secondary, data);
        fitted_line(&frame, 119, 5, view->picker_valid ? palette->text : palette->warning,
                    *view->picker_name ? view->picker_name : data);
        fitted_line(&frame, 178, 2, palette->accent,
                    footswitch_menu ? "1 / 2 to browse" : "Turn knob to browse");
        const char *footer = encoder_only ? (view->menu_open ? "Push to load  hold back" : "Push to load  hold cancel") :
                             view->menu_open ? "Push to load  " MC_BOARD_BACK_LABEL " back" : "Push to load  " MC_BOARD_BACK_LABEL " cancel";
        fitted_line(&frame, 208, 2, palette->secondary,
                    footswitch_menu ? "A load  B back" : footer);
    } else if (view->menu_open) {
        enum { MENU_ROWS = 6, MENU_TOP = 62, MENU_SPACING = 21 };
        fitted_line(&frame, 30, 3, palette->accent, "Menu");
        const unsigned count = mc_view_menu_count(view);
        if (count > MENU_ROWS) {
            snprintf(data, sizeof(data), "%u/%u", mc_view_menu_position(view) + 1u, count);
            line(&frame, 23, 2, palette->secondary, data);
            frame.lines[frame.count - 1].x = WIDTH - 16u - ((unsigned)strlen(data) * 6u - 1u) * 2u;
        }
        const unsigned first = mc_view_menu_first_row(view, MENU_ROWS);
        unsigned row = 0;
        for (unsigned i = 0; i < MC_MENU_COUNT; ++i) {
            if (!mc_view_menu_has_item(view, (McMenuItem)i)) continue;
            if (row >= first && row < first + MENU_ROWS) {
                const bool selected = i == view->menu_item;
                snprintf(data, sizeof(data), "%s%s", selected ? "> " : "", items[i]);
                fitted_line(&frame, MENU_TOP + (row - first) * MENU_SPACING, 2,
                            selected ? palette->accent : palette->text, data);
            }
            ++row;
        }
        const char *back = footswitch_menu ? "B back" : encoder_only ? "Hold back" : MC_BOARD_BACK_LABEL " back";
        if (view->menu_item == MC_MENU_USB_SETUP && view->setup_missing) {
            fitted_line(&frame, 187, 2, palette->warning, "No drive: boot 1+" MC_BOARD_BACK_LABEL);
            fitted_line(&frame, 210, 2, palette->secondary, back);
        } else if (view->menu_item == MC_MENU_USB_SETUP && (view->track_state || view->track_unsaved)) {
            fitted_line(&frame, 187, 2, palette->warning,
                        view->track_unsaved ? "Save or discard take first" : "Stop Time Engine first");
            fitted_line(&frame, 210, 2, palette->secondary, back);
        } else if (view->menu_item == MC_MENU_USB_SETUP && view->setup_sync_failed) {
            fitted_line(&frame, 187, 2, palette->warning, "Could not save setup drive");
            fitted_line(&frame, 210, 2, palette->secondary,
                        footswitch_menu ? "A retry  B back" :
                        encoder_only ? "Push to retry  hold back" : "Push to retry  " MC_BOARD_BACK_LABEL " back");
        } else {
            fitted_line(&frame, 187, 2, palette->accent,
                        footswitch_menu ? "1 / 2 to move" : "Turn knob to move");
            fitted_line(&frame, 210, 2, palette->secondary,
                        footswitch_menu ? "A select  B back" :
                        encoder_only ? "Push to select  hold back" : "Push to select  " MC_BOARD_BACK_LABEL " back");
        }
    } else if (view->tuner_active) {
        frame.tuner = true;
        frame.cents = view->cents;
        fitted_line(&frame, 30, 3, palette->accent, "Tuner");
        line(&frame, 75, 7, palette->text, view->tuner);
        snprintf(data, sizeof(data), "%+d CENTS", view->cents);
        line(&frame, 185, 2, palette->text, data);
    } else {
        frame.held_keys = view->held_keys;
        frame.background = mc_background_available();
        const bool battery_in_range = view->battery_mv >= 1900u && view->battery_mv <= 3500u;
        frame.battery_icon = view->charging || (page->display_battery && battery_in_range);
        frame.charging = view->charging;
        if (frame.battery_icon && view->battery_mv > BAT_EMPTY_MV) {
            const unsigned span = BAT_FULL_MV - BAT_EMPTY_MV;
            const unsigned fill = ((view->battery_mv - BAT_EMPTY_MV) * BAT_FILL_WIDTH + span / 2u) / span;
            frame.battery_fill = fill < BAT_FILL_WIDTH ? fill : BAT_FILL_WIDTH;
        }
        if (view->settings.wireless) {
            line(&frame, 3, 2, palette->accent, "RF");
            frame.lines[frame.count - 1].x = WIDTH - 38u;
        }
        if (*page->name) {
            fitted_line(&frame, 30, 3, palette->accent, page->name);
        } else {
            snprintf(data, sizeof(data), "Page %02u", view->page_index);
            fitted_line(&frame, 30, 3, palette->accent, data);
        }
        const bool show_program = page->display_mode == MC_DISPLAY_PROGRAM ||
                                  (page->display_mode == MC_DISPLAY_AUTO && view->has_program);
        const char *label = *view->host_text ? view->host_text : *view->remote_name ? view->remote_name : view->action;
        if (show_program) {
            if (page->display_group) {
                const unsigned width = page->display_group;
                snprintf(data, sizeof(data), "%u%c", view->program / width + page->bank_offset,
                         'A' + (int)(view->program % width));
            } else {
                snprintf(data, sizeof(data), "%03u", view->program + page->bank_offset);
            }
        }
        if (page->display_midi_log) {
            enum { LOG_TOP = 86, LOG_SPACING = 18 };
            fitted_line(&frame, 70, 2, palette->text, show_program ? data : label);
            for (unsigned i = 0; i < MC_MIDI_LOG; ++i) {
                if (!view->midi_log[i].text[0]) break;
                line(&frame, LOG_TOP + i * LOG_SPACING, 2, palette->secondary, view->midi_log[i].text);
                frame.lines[frame.count - 1].x = 8;
            }
        } else if (show_program) {
            fitted_line(&frame, 109, 9, palette->text, data);
            fitted_line(&frame, 151, 2, palette->secondary, label);
        } else {
            fitted_line(&frame, 119, 9, palette->text, label);
        }
        if (!page->display_midi_log) fitted_line(&frame, 167, 2, palette->secondary, view->midi_feedback);
        const char *track_verb = view->track_state == MC_TRACK_RECORDING ? "REC" : view->track_loop ? "LOOP" : "PLAY";
        if (view->track_unsaved) {
            snprintf(data, sizeof(data), "TRACK %u UNSAVED", view->track);
            fitted_line(&frame, 183, 2, palette->warning, data);
        } else if (view->track_state == MC_TRACK_ARMED) {
            snprintf(data, sizeof(data), "REC %u / %s", view->track, view->bpm ? "Next bar" : "Wait for clock");
            fitted_line(&frame, 183, 2, palette->accent, data);
        } else if (view->track_state == MC_TRACK_QUEUED) {
            if (view->bpm) {
                snprintf(data, sizeof(data), "TRK %u / Next %s", view->track, view->track_loop ? "bar" : "beat");
                fitted_line(&frame, 183, 2, palette->accent, data);
            } else {
                fitted_line(&frame, 183, 2, palette->accent, "Waiting for clock");
            }
        } else if (view->track_state && view->bpm) {
            snprintf(data, sizeof(data), "%u BPM / %s %u", view->bpm, track_verb, view->track);
            fitted_line(&frame, 183, 2, palette->accent, data);
        } else if (view->track_state) {
            snprintf(data, sizeof(data), "%s TRACK %u", track_verb, view->track);
            fitted_line(&frame, 183, 2, palette->accent, data);
        } else if (view->bpm) {
            const McPort input = mc_clock_input(view->settings.clock_mode);
            const char *source = input == MC_USB ? " / USB IN" :
                                 input == MC_DIN ? (view->settings.wireless ? " / RF IN" : " / DIN IN") : "";
            snprintf(data, sizeof(data), "%u BPM%s", view->bpm, source);
            fitted_line(&frame, 183, 2, palette->accent, data);
        } else if (mc_clock_input(view->settings.clock_mode) != MC_PORTS) {
            fitted_line(&frame, 183, 2, palette->secondary,
                        view->settings.clock_mode == MC_CLOCK_FOLLOW_USB ? "Waiting for USB clock" :
                        view->settings.wireless ? "Waiting for wireless clock" : "Waiting for DIN clock");
        }
        if (page->display_expression && view->expression_input) {
            frame.expression_bar = true;
            frame.expression_percent = view->expression_value;
            const char *cue = view->expression_cue == MC_EXP_HEEL ? " / MOVE TO HEEL" :
                              view->expression_cue == MC_EXP_TOE ? " / MOVE TO TOE" : "";
            snprintf(data, sizeof(data), "EXP %u  %u%%%s", view->expression_input, view->expression_value, cue);
            line(&frame, 194, 2, palette->secondary, data);
        }
        const unsigned footer_y = frame.expression_bar ? 227 : 217;
        const unsigned footer_scale = frame.expression_bar || frame.battery_icon ? 1 : 2;
        if (view->page_error && view->page_error_line) {
            snprintf(data, sizeof(data), "Page %u line %u error", view->page_error_slot, view->page_error_line);
            line(&frame, footer_y, footer_scale, palette->warning, data);
        } else if (view->page_error) {
            line(&frame, footer_y, footer_scale, palette->warning, "Check setup files");
        } else if (view->setup_missing) {
            line(&frame, footer_y, footer_scale, palette->warning,
                 footer_scale > 1 ? "No drive: boot 1+" MC_BOARD_BACK_LABEL : "No setup drive: hold 1+" MC_BOARD_BACK_LABEL " at power-on");
        } else if (page->debug_power) {
            const unsigned supply = (view->supply_mv + 50u) / 100u;
            const unsigned battery = (view->battery_mv + 50u) / 100u;
            snprintf(data, sizeof(data), "GP26 %u.%uV  GP29 %u.%uV", supply / 10u, supply % 10u,
                     battery / 10u, battery % 10u);
            line(&frame, 225, 1, palette->secondary, data);
        }
    }
    requested = frame;
    backlight_target = page->screen_brightness * PWM_STEPS_PER_PERCENT;
    if (panel_state == PANEL_READY) set_backlight_duty(backlight_target);
}

void mc_display_setup(McSetupScreen screen) {
    static const struct { const char *title, *detail; } screens[] = {
        [MC_SCREEN_USB_SETUP] = {"USB Setup", "Eject OPENCP before playing"},
        [MC_SCREEN_RAM_TRIAL] = {CAPTAIN_DEVICE_LABEL " RAM trial", "Eject OPENCP before playing"},
        [MC_SCREEN_EJECTED] = {"Drive ejected", MC_BOARD_JACKS ? "Hold encoder to play" :
                                                MC_BOARD_COMPACT ? "Hold B to play" : "Hold " MC_BOARD_BACK_LABEL " to play"},
        [MC_SCREEN_LOADING] = {"SuperMode", "Loading presets"},
        [MC_SCREEN_FORMAT] = {"Initialize drive", "Hold 1 and " MC_BOARD_BACK_LABEL " to confirm"},
        [MC_SCREEN_NO_DRIVE] = {"No setup drive", "Power on holding 1 and " MC_BOARD_BACK_LABEL " for 2 s"},
        [MC_SCREEN_SETUP_FAILED] = {"Setup failed", "Power cycle to return to stock"},
        [MC_SCREEN_BOOTSEL] = {"BOOTSEL", ""},
    };
    memset(&requested, 0, sizeof(requested));
    const Palette *palette = &palettes[MC_THEME_CLASSIC];
    fitted_line(&requested, 30, 3, palette->accent, "Open Captain");
    fitted_line(&requested, 94, 3, palette->text, screens[screen].title);
    fitted_line(&requested, 143, 2, palette->secondary, screens[screen].detail);
    backlight_target = 70 * PWM_STEPS_PER_PERCENT;
    if (panel_state == PANEL_READY) set_backlight_duty(backlight_target);
}

/* The panel lights with stale content before firmware runs, so the first image
   drawn is a boot screen rather than a blank gap before the home page. */
void mc_display_splash(void) {
    memset(&requested, 0, sizeof(requested));
    const Palette *palette = &palettes[MC_THEME_CLASSIC];
    fitted_line(&requested, 88, 3, palette->accent, "Open Captain");
    fitted_line(&requested, 132, 2, palette->text, CAPTAIN_DEVICE_LABEL);
    fitted_line(&requested, 200, 1, palette->secondary, "v" CAPTAIN_VERSION_TEXT);
    backlight_target = 70 * PWM_STEPS_PER_PERCENT;
    while (panel_state != PANEL_READY) mc_display_poll();
    const uint32_t shown = to_ms_since_boot(get_absolute_time());
    while (to_ms_since_boot(get_absolute_time()) - shown < 600u) mc_display_poll();
}

void mc_display_bootsel(void) {
    mc_display_setup(MC_SCREEN_BOOTSEL);
    const Palette *palette = &palettes[MC_THEME_CLASSIC];
    fitted_line(&requested, 132, 3, palette->accent, "RPI-RP2");
    fitted_line(&requested, 174, 2, palette->secondary, "Find in USB drives");
    while (panel_state != PANEL_READY) mc_display_poll();
    sleep_ms(1000);
}

void mc_display_calibration(const char *title, const char *prompt, const char *controls) {
    memset(&requested, 0, sizeof(requested));
    const Palette *palette = &palettes[MC_THEME_CLASSIC];
    fitted_line(&requested, 30, 3, palette->accent, "Expression setup");
    fitted_line(&requested, 91, 4, palette->text, title);
    fitted_line(&requested, 140, 2, palette->secondary, prompt);
    fitted_line(&requested, 180, 2, palette->accent, controls);
}

static void pixel(unsigned x, unsigned row, uint16_t color) {
    const unsigned panel_x = WIDTH - 1u - x;
    const unsigned offset = (row * WIDTH + panel_x) * 2u;
    rows[offset] = (uint8_t)(color >> 8);
    rows[offset + 1] = (uint8_t)color;
}

static void draw_battery_row(unsigned row, unsigned subrow, const Palette *palette) {
    /* Leftmost pixel is the high bit of each 12-bit row. */
    static const uint16_t outline[BAT_HEIGHT] = {
        0xffc, 0x804, 0x807, 0x807, 0x807, 0x807, 0x804, 0xffc
    };
    static const uint16_t bolt[BAT_HEIGHT] = {
        0x000, 0x020, 0x060, 0x0e0, 0x070, 0x060, 0x040, 0x000
    };
    if (row > 0 && row + 1u < BAT_HEIGHT) {
        const uint16_t fill = drawing.charging ? palette->divider : palette->accent;
        for (unsigned x = BAT_FILL_LEFT; x < BAT_FILL_LEFT + drawing.battery_fill; ++x)
            pixel(x, subrow, fill);
    }
    const unsigned mask = outline[row] | (drawing.charging ? bolt[row] : 0u);
    const uint16_t ink = drawing.charging ? palette->accent : palette->secondary;
    for (unsigned col = 0; col < BAT_WIDTH; ++col) {
        if (mask & (1u << (BAT_WIDTH - 1u - col))) {
            for (unsigned dx = 0; dx < BAT_SCALE; ++dx)
                pixel(BAT_LEFT + col * BAT_SCALE + dx, subrow, ink);
        }
    }
}

static void draw_row(unsigned y, unsigned subrow) {
    const Palette *palette = &palettes[drawing.theme];
    static uint16_t image[WIDTH];
    const bool background = drawing.background && mc_background_row(y, image);
    for (unsigned x = 0; x < WIDTH; ++x) {
        pixel(x, subrow, background ? image[x] : y == 51 && x >= 16 && x < 224 ? palette->divider : palette->background);
    }
    if (drawing.battery_icon && y >= BAT_TOP && y < BAT_TOP + BAT_HEIGHT * BAT_SCALE)
        draw_battery_row((y - BAT_TOP) / BAT_SCALE, subrow, palette);
    if (drawing.held_keys && y >= 55 && y <= 58) {
        const unsigned spacing = 210u / MC_BOARD_SWITCH_COUNT;
        unsigned left = 16u;
        for (unsigned i = 0; i < MC_KEYS; ++i) {
            if (!(MC_BOARD_ACTIVE_KEYS & (1u << i))) continue;
            if (drawing.held_keys & (1u << i)) {
                for (unsigned x = left; x < left + spacing - 2u; ++x) pixel(x, subrow, palette->accent);
            }
            left += spacing;
        }
    }
    if (drawing.expression_bar && y >= EXP_TOP && y < EXP_TOP + EXP_HEIGHT) {
        const unsigned filled = drawing.expression_percent * EXP_WIDTH / 100u;
        for (unsigned x = 0; x < EXP_WIDTH; ++x) {
            pixel(EXP_LEFT + x, subrow, x < filled ? palette->accent : palette->divider);
        }
    }
    if (drawing.tuner && y >= 140 && y <= 151) {
        const unsigned marker = (unsigned)(120 + drawing.cents * 2);
        for (unsigned x = 20; x <= 220; ++x) {
            if (x == 120 || (x >= marker - 2 && x <= marker + 2)) {
                pixel(x, subrow, x == 120 ? palette->secondary : palette->accent);
            } else if (y == 145) pixel(x, subrow, palette->secondary);
        }
    }
    for (unsigned i = 0; i < drawing.count; ++i) {
        const Text *item = &drawing.lines[i];
        if (y < item->y || y >= item->y + item->scale * 7u) continue;
        const unsigned glyph_y = (y - item->y) / item->scale;
        for (unsigned j = 0; item->text[j]; ++j) {
            const unsigned mask = glyph_row((unsigned char)item->text[j], glyph_y);
            for (unsigned col = 0; col < 5; ++col) {
                if (!(mask & (1u << (4u - col)))) continue;
                const unsigned start = item->x + (j * 6u + col) * item->scale;
                for (unsigned x = start; x < start + item->scale; ++x) pixel(x, subrow, item->ink);
            }
        }
    }
}

void mc_display_poll(void) {
    poll_backlight();
    if (strip_sending && dma_channel_is_busy((unsigned)strip_dma)) return;
    finish_strip();
    if (current_row >= HEIGHT) {
        if (!memcmp(&requested, &drawing, sizeof(requested))) return;
        drawing = requested;
        current_row = 0;
    }
    /* Flip both axes at render time to retain the panel's tested address window. */
    for (unsigned i = 0; i < ROWS; ++i) {
        draw_row(HEIGHT - 1u - (current_row + i), i);
    }
    /* Most frame changes touch a few strips, such as a held-switch marker. */
    const uint32_t hash = hash_rows();
    uint32_t *sent = &strip_hash[current_row / ROWS];
    if (panel_state != PANEL_LOADING && *sent == hash) {
        current_row += ROWS;
        return;
    }
    *sent = hash;
    const unsigned start = current_row + ROW_OFFSET, end = start + ROWS - 1u;
    command(0x2a, (const uint8_t[]){0, 0, 0, WIDTH - 1}, 4);
    command(0x2b, (const uint8_t[]){(uint8_t)(start >> 8), (uint8_t)start,
                                    (uint8_t)(end >> 8), (uint8_t)end}, 4);
    command(0x2c, NULL, 0);
    send_strip();
    current_row += ROWS;
    if (panel_state == PANEL_LOADING && current_row == HEIGHT) {
        finish_strip();
        command(0x29, NULL, 0); /* Start scanout before allowing light through. */
        panel_on_ms = to_ms_since_boot(get_absolute_time());
        panel_state = PANEL_STARTING;
    }
}
