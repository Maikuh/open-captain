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
    "[GlobalSetup]\nmidithrough=[all]\npc_bank_preselect=[on]\npc_bank_select=[2]\npage_select_cc=[1][100]\ndouble_ms=[100]\n"
    "[key1]\nledmode=[select1]\nfeedback=[PC][1][1]\nfeedback2=[CC][1][21][0][127]\nledanim1=[spin][beat]\nshort_dw1=[1][PC][auto1][-]\n"
    "[key2]\nledreset=[select1]\nledgesture=[short][short][long]\nkeytimes=[2]\nshort_up1=[1][CCT][20][127]\nlong1=[1][CCT][22][10]\n"
    "double1=[1][CCRamp][7][0][127][200][reverse]\ndouble2=[1][PC][bank_inc][-]\n"
    "[key3]\nledmode=[momentary]\nshort_dw1=[1][CCRamp][7][127][0][60000][reset] [1][CCRamp][8][0][9][10][hold]\n"
    "[key4]\nledcontrol=[host]\nfeedback=[CC][1][20][0][127]\nfeedback4=[PC][1][3]\nshort_up1=[1][CCRamp][9][0][5][50][hold]\n"
    "[key5]\nledmode=[momentary_inverse]\nshort_dw1=[1][PC][bank_dec][-]\nlong1=[panic]\n",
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

static bool load_track(void *context, unsigned number, McTrack *track) {
    (void)context;
    if (number != 1) return false;
    return mc_track_append(track, 5, (const uint8_t[]){0x90, 60, 100}, 3) && mc_track_append(track, 20, NULL, 0);
}

static bool save_track(void *context, unsigned number, const McTrack *track, uint32_t duration) {
    (void)context;
    (void)number;
    (void)duration;
    return !track->length || track->rows[track->length - 1].size <= MC_MIDI_MAX;
}

/* Each input pair is an action and a value: a MIDI byte on USB or DIN, a switch state, an
   expression position, an encoder turn, or a time step with a clock poll. */
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static McController mc;
    const McPlatform platform = {.has_page = has_page, .load_page = load_page, .midi = sink,
        .has_track = has_track, .load_track = load_track, .save_track = save_track};
    uint32_t now = 0;
    uint16_t keys = 0;
    mc_controller_init(&mc, platform, size ? (data[0] >> 1) % 3u : 0, 0, now);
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
