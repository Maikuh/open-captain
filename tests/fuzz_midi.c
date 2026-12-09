#include "captain/controller.h"

#include <stddef.h>
#include <stdint.h>

/* Pages that enable every incoming-MIDI path: external control, RGB SysEx, switch feedback,
   host text, Kemper Player feedback, expression pickup and thru. */
static const char *const pages[] = {
    "[GlobalSetup]\nexternalmidicontrol=[on]\nexternalmidicontrolch=[16]\nmidithrough=[on]\n"
    "display_text_ch=[1]\nexp1_pickup=[on]\nexp1_cc=[11]\nexp1_heel=[1][CC][43][0]\n"
    "[key1]\nkeytimes=[3]\nfeedback=[CCSteps][1][27][0][64][127]\nshort_dw1=[1][PC][3][-]\n"
    "[key2]\nledmode=[select]\nfeedback=[PC][1][0]\nshort_up1=[timeengine][record]\n"
    "[keyA]\nledmode=[tap]\nshort_dw1=[1][CC][80][autotap]\nlong1=[panic]\n"
    "[keyB]\nshort_dw1=[preset][value_inc] [timeengine][begin]\n",
    "[GlobalSetup]\nkemper_player=[on]\nmidithrough=[on]\n[key1]\nshort_dw1=[1][PC][1][-]\n"
    "[key3]\nshort_dw1=[1][CCT][17][127]\n",
};

typedef struct { const char *text; } Source;

static int next_char(void *context) {
    Source *source = context;
    return *source->text ? (unsigned char)*source->text++ : -1;
}

static bool has_page(void *context, unsigned page) {
    (void)context;
    return page < sizeof(pages) / sizeof(pages[0]);
}

static bool load_page(void *context, unsigned page, McPage *target) {
    if (!has_page(context, page)) return false;
    Source source = {pages[page]};
    McParseReport report;
    mc_page_defaults(target);
    return mc_page_parse(target, next_char, &source, &report);
}

static void sink(void *context, McPort port, const uint8_t *bytes, unsigned length) {
    (void)context;
    (void)port;
    volatile uint8_t last = length ? bytes[length - 1] : 0;
    (void)last;
}

static bool has_track(void *context, unsigned track) {
    (void)context;
    return track == 1;
}

static bool load_track(void *context, unsigned track, McTrackRow *rows, unsigned *length) {
    (void)context;
    if (track != 1 || *length < 2) return false;
    rows[0] = (McTrackRow){.at = 5, .size = 3, .bytes = {0x90, 60, 100}};
    rows[1] = (McTrackRow){.at = 20};
    *length = 2;
    return true;
}

static bool save_track(void *context, unsigned track, const McTrackRow *rows, unsigned length,
                       uint32_t duration) {
    (void)context;
    (void)track;
    (void)duration;
    return !length || rows[length - 1].size <= MC_MIDI_MAX;
}

/* Each input pair is an action and a value: a MIDI byte on USB or DIN, a switch state, an
   expression position, an encoder turn, or a time step with a clock poll. */
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static McController mc;
    const McPlatform platform = {.has_page = has_page, .load_page = load_page, .midi = sink,
        .has_track = has_track, .load_track = load_track, .save_track = save_track};
    uint32_t now = 0;
    uint16_t keys = 0;
    mc_controller_init(&mc, platform, 0, 0, now);
    if (size && data[0] & 1) {
        mc_controller_set_settings(&mc, (McSettings){.clock_mode = MC_CLOCK_FOLLOW_USB,
                                                     .track_start = MC_TRACK_LOOP_1_BAR});
    }
    for (size_t i = 1; i + 1 < size; i += 2) {
        const uint8_t value = data[i + 1];
        switch (data[i] % 6u) {
            case 0: mc_controller_midi(&mc, MC_USB, value); break;
            case 1: mc_controller_midi(&mc, MC_DIN, value); break;
            case 2: keys = (uint16_t)(value << (data[i] & 0x80u ? 2 : 0)); break;
            case 3: mc_controller_expression(&mc, data[i] >> 7, value & 0x7fu); break;
            case 4: mc_controller_encoder(&mc, (int8_t)value % 3, value & 0x80u); break;
            default:
                now += value;
                mc_controller_clock_poll(&mc, now * 1000u);
                break;
        }
        mc_controller_poll(&mc, keys, now);
    }
    return 0;
}
