#include "captain/charge.h"
#include "captain/state_log.h"
#include "captain/controller.h"
#include "captain/expression.h"
#include "captain/led_timing.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    unsigned midi_count, hid_count, page, tracks_saved;
    uint16_t active_keys;
    uint8_t midi[128][MC_MIDI_MAX];
    unsigned length[128];
    McView view;
    bool fail_track_save;
} Fixture;
static McController controller;
static Fixture fixture;

static int string_byte(void *context) {
    const char **text = context;
    if (!**text) return -1;
    return (unsigned char)*(*text)++;
}

static bool load_text(McPage *page, const char *text) {
    mc_page_defaults(page);
    McParseReport report;
    const bool success = mc_page_parse(page, string_byte, &text, &report);
    if (!success) fprintf(stderr, "%s\n", report.message);
    return success;
}

static bool page_exists(void *context, unsigned page) {
    (void)context;
    return page <= 2;
}

static bool page_load(void *context, unsigned page, McPage *target) {
    (void)context;
    const char *source[] = {
        "\xef\xbb\xbf[GlobalSetup]\r\npage_name = [Test]\r\n"
        "externalmidicontrol = [on]\nexternalmidicontrolch = [16]\nledbright=[100]\n"
        "CC_value_gropnumber=[14][3][15][2]\n"
        "[key1]\nkeytimes=[2]\nledcolor0=[0x000000]\nledcolor1=[0xaabbcc]\n"
        "ledcolor2=[0x123456]\nshort_dw1_name=[Test chord]\n"
        "short_dw1=[1][NT][60][127] [1][NT][64][127]\n"
        "short_up1=[1][NT][60][0] [1][NT][64][0]\n"
        "long1=[1][CC][30][127]\nlong_up1=[1][CC][30][0]\n"
        "short_dw2=[1][CC][12][127]\n"
        "[key2]\nshort_dw1=[HID][delay][50][END] [HID][send][A][b][END] "
        "[SysEX][01][02][END] [preset][value_inc] [1][PC][5][-]\n"
        "[key3]\nshort_dw1=[1][CCT][40][127]\n"
        "[key4]\nshort_dw1=[1][CC][14][bank_inc] [1][CC][14][auto1]\n"
        "[key5]\nshort_dw1=[timeengine][record] [1][CC][70][2]\n"
        "[keyA]\nshort_dw1=[timeengine][stop]\n"
        "[keyB]\nshort_dw1=[timeengine][begin]\n",
        "[GlobalSetup]\npage_name=[Page one]\nexternalmidicontrol=[on]\n"
        "pc_open_num=[0]\ndisplay_number_ABC=[abc5]\ndisplay_bank_offset=[1]\n"
        "display_theme=[amber]\n[key1]\nshort_dw1_name=[SCN1]\nshort_dw1=[1][CC][70][127]\n"
        "short_dw2=[1][PC][5][-]\n",
        "[key1]\ninvalid line\n"
    };
    return page <= 2 && load_text(target, source[page]);
}

static void page_remember(void *context, unsigned page) {
    ((Fixture *)context)->page = page;
}

static void midi(void *context, McPort port, const uint8_t *bytes, unsigned length) {
    Fixture *f = context;
    if (port != MC_DIN) return;
    assert(f->midi_count < 128);
    f->length[f->midi_count] = length;
    memcpy(f->midi[f->midi_count++], bytes, length);
}

static bool hid(void *context, McHidOp op, const uint8_t *data, unsigned length) {
    Fixture *f = context;
    assert(op == MC_HID_TEXT && length == 2 && !memcmp(data, "Ab", 2));
    ++f->hid_count;
    return true;
}

static void show(void *context, const McView *view) { ((Fixture *)context)->view = *view; }

static bool load_track(void *context, unsigned number, McTrack *track) {
    (void)context;
    assert(number == 1 && !track->length);
    return mc_track_append(track, 5, (const uint8_t[]){0xb0, 7, 99}, 3) && mc_track_append(track, 10, NULL, 0);
}

static bool save_track(void *context, unsigned number, const McTrack *track, uint32_t duration) {
    assert(number == 1 && track->length == 1 && duration > 0);
    assert(track->rows[0].at == 0 && track->rows[0].size == 3 && mc_track_bytes(track, 0)[1] == 70);
    Fixture *fixture = context;
    if (fixture->fail_track_save) return false;
    ++fixture->tracks_saved;
    return true;
}

static void start(unsigned held, uint32_t now) {
    memset(&fixture, 0, sizeof(fixture));
    const McPlatform platform = {.context = &fixture, .has_page = page_exists, .load_page = page_load,
        .remember_page = page_remember, .midi = midi, .hid = hid, .show = show,
        .load_track = load_track, .save_track = save_track};
    mc_controller_init(&controller, platform, 0, (uint16_t)held, now);
}

static void poll(unsigned keys, uint32_t now) {
    mc_controller_poll(&controller, (uint16_t)keys, now);
}

static void set_keys(unsigned keys, uint32_t now) {
    poll(keys, now);
    poll(keys, now + 16);
}

static void input(const uint8_t *bytes, unsigned size) {
    for (unsigned i = 0; i < size; ++i) mc_controller_midi(&controller, MC_USB, bytes[i]);
}

static void test_gestures(void) {
    start(1, 0);
    poll(1, 0);
    assert(fixture.view.held_keys == 1 && !fixture.midi_count);
    set_keys(0, 10);
    assert(!fixture.view.held_keys && !fixture.midi_count);
    set_keys(1, 30);
    assert(fixture.view.held_keys == 1);
    assert(fixture.midi_count == 2);
    assert(fixture.midi[0][0] == 0x90 && fixture.midi[1][1] == 64);
    assert(!strcmp(fixture.view.midi_feedback, "Note 64 127 / Ch 1"));
    assert(!strcmp(fixture.view.action, "Test chord"));
    assert(fixture.view.leds[0][2] == 0xaabbcc);
    poll(1, 1046);
    set_keys(0, 1050);
    assert(fixture.midi_count == 4);
    assert(fixture.midi[2][1] == 30 && fixture.midi[2][2] == 127);
    assert(fixture.midi[3][1] == 30 && fixture.midi[3][2] == 0);
    set_keys(1, 1080);
    assert(fixture.midi_count == 5 && fixture.midi[4][1] == 12);
    assert(fixture.view.leds[0][0] == 0x123456);
    set_keys(0, 1110);
    set_keys(1, 1140);
    set_keys(0, 1170);
    assert(fixture.midi_count == 9 && fixture.midi[8][2] == 0);
}

static bool no_room(void *context, McPort port, unsigned length) {
    (void)context;
    (void)port;
    return length < 40;
}

typedef struct { unsigned count, length; McPort port; uint8_t bytes[MC_MIDI_MAX]; } MidiCapture;

static void capture_route(void *context, McPort port, const uint8_t *bytes, unsigned length) {
    MidiCapture *capture = context;
    ++capture->count;
    capture->port = port;
    capture->length = length;
    memcpy(capture->bytes, bytes, length);
}

static const char *source_text;

static bool source_page(void *context, unsigned page, McPage *target) {
    (void)context;
    return !page && load_text(target, source_text);
}

/* Starts the controller on a page given as text. */
static void start_text(const char *text) {
    memset(&fixture, 0, sizeof(fixture));
    source_text = text;
    const McPlatform platform = {.context = &fixture, .load_page = source_page, .midi = midi, .show = show};
    mc_controller_init(&controller, platform, 0, 0, 0);
}

static void test_long_press_without_long_actions(void) {
    start_text("[key1]\nshort_dw1=[1][CC][33][127]\nshort_up1=[1][CC][33][0]\n"
               "[key2]\nshort_up1=[1][CC][34][0]\nlong1=[1][CC][35][1]\n"
               "[key3]\nkeytimes=[2]\nshort_up1=[1][CC][36][1]\nshort_up2=[1][CC][36][2]\nlong_up2=[1][CC][36][3]\n");
    set_keys(MC_KEY_1, 10);
    poll(MC_KEY_1, 1100);
    set_keys(0, 2000);
    assert(fixture.midi_count == 2 && fixture.midi[1][1] == 33 && !fixture.midi[1][2]);
    set_keys(MC_KEY_2, 3000);
    poll(MC_KEY_2, 4100);
    set_keys(0, 5000);
    assert(fixture.midi_count == 3 && fixture.midi[2][1] == 35);
    for (uint32_t at = 6000; at <= 9000; at += 3000) {
        set_keys(MC_KEY_3, at);
        poll(MC_KEY_3, at + 1100);
        set_keys(0, at + 2000);
    }
    assert(fixture.midi_count == 5 && fixture.midi[3][2] == 1 && fixture.midi[4][2] == 3);
}

static void test_scene_ignores_hold(void) {
    start_text("[key1]\nledmode=[select]\nshort_up1=[1][CC][1][1]\n"
               "[key2]\nledmode=[select]\nshort_up1=[1][CC][2][1]\nlong1=[1][CC][68][127]\nlong_up1=[1][CC][68][0]\n"
               "[key3]\nledmode=[select]\nshort_dw1=[1][CC][3][1]\nlong1=[1][CC][69][127]\n");
    set_keys(MC_KEY_1, 10);
    set_keys(0, 40);
    assert(controller.selected[0] == 0);
    set_keys(MC_KEY_2, 100);
    poll(MC_KEY_2, 1200);
    set_keys(0, 1300);
    assert(fixture.midi_count == 3 && controller.selected[0] == 0);
    set_keys(MC_KEY_2, 2000);
    set_keys(0, 2040);
    assert(fixture.midi_count == 4 && controller.selected[0] == 1);
    set_keys(MC_KEY_3, 3000);
    assert(controller.selected[0] == 2);
}

static void test_state_follows_incoming_midi(void) {
    start_text("[GlobalSetup]\ngroup_number=[5]\npc_bank_select=[2]\nCC_value_groupnumber=[14][3]\n"
               "[key1]\nshort_dw1=[1][PC][value_inc][-]\n[key2]\nshort_dw1=[1][PC][bank_dec][-]\n"
               "[key3]\nshort_dw1=[1][PC][auto2][-]\n[key4]\nshort_dw1=[1][CC][14][value_dec]\n"
               "[key5]\nshort_dw1=[1][CCT][20][127]\n[keyA]\nshort_dw1=[1][CCT][21][0]\n"
               "[keyB]\nshort_dw1=[1][CCT][22][10]\n[keyC]\nshort_dw1=[1][PC][130][-]\n");
    input((uint8_t[]){0xc0, 41}, 2);
    assert(!fixture.midi_count && controller.view.program == 41 && controller.view.bank == 8);
    set_keys(MC_KEY_1, 10);
    assert(fixture.midi[0][1] == 42);
    input((uint8_t[]){0xc0, 33}, 2);
    input((uint8_t[]){0xc1, 99}, 2);
    assert(controller.view.program == 33 && controller.program[1] == 99);
    set_keys(MC_KEY_2, 40);
    assert(fixture.midi[1][1] == 28);
    input((uint8_t[]){0xc0, 11}, 2);
    set_keys(MC_KEY_3, 70);
    assert(fixture.midi[2][1] == 12);
    set_keys(MC_KEY_C, 100);
    input((uint8_t[]){0xc0, 2}, 2);
    assert(controller.view.program == 130);

    input((uint8_t[]){0xb0, 14, 50}, 3);
    set_keys(MC_KEY_4, 130);
    assert(fixture.midi[4][2] == 49);

    input((uint8_t[]){0xb0, 20, 127, 21, 127}, 5);
    set_keys(MC_KEY_5, 160);
    assert(fixture.midi[5][1] == 20 && !fixture.midi[5][2]);
    set_keys(MC_KEY_A, 190);
    assert(fixture.midi[6][1] == 21 && !fixture.midi[6][2]);
    input((uint8_t[]){0xb0, 20, 0}, 3);
    set_keys(0, 200);
    set_keys(MC_KEY_5, 220);
    assert(fixture.midi[7][2] == 127);

    set_keys(MC_KEY_B, 250);
    assert(fixture.midi[8][1] == 22 && fixture.midi[8][2] == 10);
    input((uint8_t[]){0xb0, 22, 10}, 3);
    set_keys(0, 280);
    set_keys(MC_KEY_B, 310);
    assert(fixture.midi[9][1] == 22 && !fixture.midi[9][2]);
}

static void test_led_animation(void) {
    static McPage rejected;
    assert(!load_text(&rejected, "[key1]\nledanim1=[flash][50]\n"));
    assert(!load_text(&rejected, "[key1]\nledanim1=[wobble]\n"));
    start_text("[GlobalSetup]\nledbright=[100]\n[key1]\nkeytimes=[3]\nfeedback=[CCSteps][1][27][0][64][127]\n"
               "ledcolor0=[0x000000]\nledcolor1=[0x101010]\nledcolor2=[0xff0000]\nledanim2=[flash][400]\n"
               "ledcolor3=[0x00ff00]\nledanim3=[spin][300]\n[key2]\nledcolor0=[0x0000ff]\nledanim0=[flash][beat]\n");
    input((uint8_t[]){0xb0, 27, 64}, 3);
    poll(0, 800);
    assert(!fixture.midi_count && fixture.view.leds[0][0] == 0xff0000 && !fixture.view.leds[1][0]);
    poll(0, 1000);
    assert(!fixture.view.leds[0][0] && fixture.view.leds[1][0]);
    poll(0, 1200);
    assert(fixture.view.leds[0][0] == 0xff0000 && fixture.view.leds[1][0]);
    poll(0, 1300);
    assert(!fixture.view.leds[1][0]);
    input((uint8_t[]){0xb0, 27, 0}, 3);
    poll(0, 1450);
    assert(fixture.view.leds[0][0] == 0x101010);
    input((uint8_t[]){0xb0, 27, 127}, 3);
    for (unsigned led = 0; led < 3; ++led) {
        poll(0, 1500 + led * 100);
        for (unsigned i = 0; i < 3; ++i) assert(fixture.view.leds[0][i] == (i == led ? 0x00ff00u : 0x001e00u));
    }

    mc_controller_set_settings(&controller, (McSettings){.clock_mode = MC_CLOCK_SEND_USB});
    mc_controller_clock_poll(&controller, 0);
    mc_controller_clock_poll(&controller, 100000);
    poll(0, 2000);
    assert(fixture.view.leds[1][0]);
    mc_controller_clock_poll(&controller, 400000);
    poll(0, 2001);
    assert(!fixture.view.leds[1][0]);
}

static void test_momentary_light(void) {
    start_text("[GlobalSetup]\nledbright=[100]\nexternalmidicontrol=[on]\n"
               "[key1]\nledmode=[momentary]\nledcolor0=[0x000001]\nledcolor1=[0xff0000]\nshort_dw1=[1][CC][1][127]\nshort_up1=[1][CC][1][0]\n"
               "[key2]\nledmode=[momentary_inverse]\nledcolor0=[0x000001]\nledcolor1=[0x00ff00]\nshort_dw1=[menu]\n");
    poll(0, 0);
    assert(fixture.view.leds[0][0] == 1 && fixture.view.leds[1][0] == 0x00ff00);
    set_keys(MC_KEY_1, 10);
    assert(fixture.view.leds[0][0] == 0xff0000);
    set_keys(0, 40);
    assert(fixture.view.leds[0][0] == 1);
    input((uint8_t[]){0xbf, 1, 1}, 3);
    poll(0, 60);
    assert(fixture.view.leds[0][0] == 0xff0000);
    input((uint8_t[]){0xbf, 1, 3}, 3);
    poll(0, 70);
    assert(fixture.view.leds[0][0] == 1);
    set_keys(MC_KEY_2, 80);
    assert(fixture.view.menu_open && fixture.view.leds[1][0] == 1);
    set_keys(0, 110);
    assert(fixture.view.leds[1][0] == 0x00ff00);
}

static void test_host_controlled_light(void) {
    start_text("[GlobalSetup]\nledbright=[100]\nexternalmidicontrol=[on]\n"
               "[key1]\nledcontrol=[host]\nkeytimes=[2]\nfeedback=[CC][1][27][0][127]\nledcolor1=[0xff0000]\n"
               "short_dw1=[1][CC][27][127]\nshort_dw2=[1][CC][27][0]\n"
               "[key2]\nledmode=[select]\nledcontrol=[host]\nfeedback=[PC][1][1]\nledcolor1=[0x00ff00]\nshort_dw1=[1][PC][1][-]\n"
               "[key3]\nledmode=[select]\nledcontrol=[host]\nfeedback=[PC][1][2]\nledcolor1=[0x0000ff]\nshort_dw1=[1][PC][2][-]\n");
    input((uint8_t[]){0xf0, 0, 4, 0x10, 1, 0, 0, 5, 0, 0, 5, 0, 0, 5, 0xf7}, 15);
    input((uint8_t[]){0xc0, 1}, 2);
    set_keys(MC_KEY_1, 10);
    set_keys(0, 40);
    set_keys(MC_KEY_3, 70);
    assert(fixture.midi_count == 2 && fixture.view.leds[0][0] == 0x00000a && controller.selected[0] == 1);
    input((uint8_t[]){0xb0, 27, 127, 0xc0, 2}, 5);
    poll(MC_KEY_3, 90);
    assert(fixture.view.leds[0][0] == 0xff0000 && controller.selected[0] == 2 && fixture.view.leds[2][0] == 0x0000ff);
}

static void test_gesture_leds(void) {
    static McPage rejected;
    assert(!load_text(&rejected, "[key1]\nledgesture=[short][long]\n"));
    assert(!load_text(&rejected, "[key1]\nledgesture=[short][short][long][long]\n"));
    assert(!load_text(&rejected, "[key1]\nledgesture=[short][maybe][long]\n"));
    start_text("[GlobalSetup]\nledbright=[100]\n[key1]\nledgesture=[short][short][long]\n"
               "ledcolor0=[0x000001][0x000001][0x000002]\nledcolor1=[0x00ff00][0x00ff00][0xff0000]\n"
               "short_up1=[1][CCT][20][127]\nlong1=[1][CCT][21][127]\n");
    set_keys(MC_KEY_1, 10);
    assert(fixture.view.leds[0][0] == 1 && fixture.view.leds[0][2] == 2);
    set_keys(0, 40);
    assert(fixture.view.leds[0][0] == 0x00ff00 && fixture.view.leds[0][2] == 2);
    set_keys(MC_KEY_1, 100);
    poll(MC_KEY_1, 1200);
    set_keys(0, 1300);
    assert(fixture.midi_count == 2 && fixture.view.leds[0][1] == 0x00ff00 && fixture.view.leds[0][2] == 0xff0000);
    input((uint8_t[]){0xb0, 20, 0}, 3);
    poll(0, 1400);
    assert(fixture.view.leds[0][0] == 1 && fixture.view.leds[0][2] == 0xff0000);
}

static void test_scene_resets_stomps(void) {
    static McPage rejected;
    assert(!load_text(&rejected, "[key1]\nledreset=[tap]\n"));
    start_text("[GlobalSetup]\nledbright=[100]\n"
               "[key1]\nledmode=[select1]\nshort_dw1=[1][PC][1][-]\n"
               "[key2]\nledmode=[select1]\nfeedback=[PC][1][2]\nshort_dw1=[1][PC][2][-]\n"
               "[key3]\nledreset=[select1]\nkeytimes=[2]\nledcolor1=[0x00ff00]\nshort_dw1=[1][CCT][20][127]\nshort_dw2=[1][CCT][20][127]\n"
               "[key4]\nledcolor1=[0x0000ff]\nshort_dw1=[1][CC][21][127]\n"
               "[key5]\nledreset=[select1]\nledcolor1=[0xff0000]\nfeedback=[PC][1][2]\n");
    set_keys(MC_KEY_1, 10);
    set_keys(MC_KEY_3, 40);
    set_keys(MC_KEY_4, 70);
    set_keys(MC_KEY_1, 100);
    assert(fixture.midi_count == 4 && fixture.view.leds[2][0] == 0x00ff00);
    set_keys(MC_KEY_2, 130);
    assert(fixture.midi_count == 5 && !fixture.view.leds[2][0] && fixture.view.leds[3][0] == 0x0000ff);
    set_keys(MC_KEY_3, 160);
    assert(fixture.midi[5][1] == 20 && fixture.midi[5][2] == 127 && controller.keys[2].step == 0);
    set_keys(MC_KEY_1, 190);
    input((uint8_t[]){0xc0, 2}, 2);
    poll(MC_KEY_1, 210);
    assert(controller.selected[1] == 1 && !fixture.view.leds[2][0] && fixture.view.leds[4][0] == 0xff0000);
}

static void test_feedback_sources(void) {
    static McPage rejected;
    assert(!load_text(&rejected, "[key1]\nfeedback2=[CCSteps][1][22][0][1]\nkeytimes=[2]\n"));
    start_text("[GlobalSetup]\nledbright=[100]\n"
               "[key1]\nfeedback=[CC][1][21][0][127]\nfeedback2=[CC][1][22][0][127]\nfeedback3=[CC][1][23][0][127]\n"
               "ledcolor0=[0x000001]\nledcolor1=[0xff0000]\nledcolor2=[0x00ff00]\nledcolor3=[0x0000ff]\n"
               "[key2]\nkeytimes=[2]\nfeedback=[CC][1][21][0][127]\nfeedback2=[PC][1][9]\n"
               "ledcolor1=[0xff0000]\nledcolor2=[0x00ff00]\n");
    const struct { uint8_t cc, value; uint32_t color; } steps[] = {
        {21, 127, 0xff0000}, {23, 127, 0x0000ff}, {22, 127, 0x0000ff}, {22, 50, 0x0000ff}, {23, 0, 0x00ff00},
        {22, 0, 0xff0000}, {21, 0, 0x000001}};
    for (unsigned i = 0; i < sizeof(steps) / sizeof(steps[0]); ++i) {
        input((uint8_t[]){0xb0, steps[i].cc, steps[i].value}, 3);
        poll(0, 10 + i);
        assert(fixture.view.leds[0][0] == steps[i].color);
    }
    input((uint8_t[]){0xb0, 21, 127, 0xc0, 9}, 5);
    poll(0, 50);
    assert(fixture.view.leds[1][0] == 0x00ff00 && controller.keys[1].step == 0);
    input((uint8_t[]){0xc0, 8}, 2);
    poll(0, 60);
    assert(fixture.view.leds[1][0] == 0xff0000 && controller.keys[1].step == 1);
}

static void test_page_select_cc(void) {
    start(0, 0);
    static McPage page;
    assert(load_text(&page, "[GlobalSetup]\npage_select_cc=[2][64]\n") && page.page_select_cc.first_cc == 64);
    assert(!load_text(&page, "[GlobalSetup]\npage_select_cc=[0][64]\n"));
    assert(!load_text(&page, "[GlobalSetup]\npage_select_cc=[2]\n"));
    controller.pages[controller.page_slot].page_select_cc = (McPageSelectCc){2, 64};
    input((uint8_t[]){0xb1, 65, 0, 65 + 50, 127}, 5);
    input((uint8_t[]){0xb0, 65, 127}, 3);
    poll(0, 10);
    assert(controller.view.page_index == 0);
    input((uint8_t[]){0xb1, 65, 127}, 3);
    poll(0, 20);
    assert(controller.view.page_index == 1);
}

static void test_bank_preselect(void) {
    start_text("[GlobalSetup]\ngroup_number=[5]\npc_bank_preselect=[on]\n"
               "[key1]\nshort_dw1=[1][PC][bank_inc][-]\n[key2]\nshort_dw1=[1][PC][bank_dec][-]\n"
               "[key3]\nshort_dw1=[1][PC][auto3][-]\n[key4]\nshort_dw1=[1][PC][value_inc][-]\n");
    set_keys(MC_KEY_1, 10);
    set_keys(0, 40);
    set_keys(MC_KEY_1, 70);
    set_keys(0, 100);
    set_keys(MC_KEY_1, 130);
    set_keys(MC_KEY_2, 160);
    assert(!fixture.midi_count && fixture.view.bank == 2 && !strcmp(fixture.view.action, "Bank 2"));
    set_keys(MC_KEY_3, 190);
    assert(fixture.midi_count == 1 && fixture.midi[0][1] == 13 && !fixture.view.action[0]);
    set_keys(MC_KEY_1, 220);
    input((uint8_t[]){0xc0, 40}, 2);
    set_keys(MC_KEY_3, 250);
    assert(fixture.midi_count == 2 && fixture.midi[1][1] == 43);
    set_keys(MC_KEY_1, 280);
    set_keys(MC_KEY_4, 310);
    assert(fixture.midi_count == 3 && fixture.midi[2][1] == 44);
}

static void test_double_press(void) {
    static McPage rejected;
    assert(!load_text(&rejected, "[GlobalSetup]\ndouble_ms=[50]\n"));
    start_text("[GlobalSetup]\ndouble_ms=[250]\n"
               "[key1]\nkeytimes=[2]\nshort_dw1=[1][CC][1][1]\nshort_up1=[1][CC][1][2]\ndouble1=[1][CC][1][3]\n"
               "short_up2=[1][CC][1][4]\n[key2]\nshort_up1=[1][CC][2][1]\n"
               "[key3]\nlong1=[1][CC][3][1]\nlong_up1=[1][CC][3][2]\ndouble1=[1][CC][3][3]\n");
    set_keys(MC_KEY_1, 10);
    set_keys(0, 100);
    assert(fixture.midi_count == 1);
    set_keys(MC_KEY_1, 200);
    assert(fixture.midi_count == 2 && fixture.midi[1][2] == 3);
    poll(MC_KEY_1, 1500);
    set_keys(0, 1600);
    assert(fixture.midi_count == 2 && controller.keys[0].step == 1);
    set_keys(MC_KEY_1, 1700);
    set_keys(0, 1750);
    assert(fixture.midi_count == 3 && fixture.midi[2][2] == 4);
    set_keys(MC_KEY_1, 2000);
    set_keys(0, 2100);
    poll(0, 2360);
    assert(fixture.midi_count == 4);
    poll(0, 2366);
    assert(fixture.midi_count == 5 && fixture.midi[4][2] == 2 && controller.keys[0].step == 1);
    set_keys(MC_KEY_2, 3000);
    set_keys(0, 3050);
    assert(fixture.midi_count == 6);
    set_keys(MC_KEY_3, 4000);
    poll(MC_KEY_3, 5100);
    set_keys(0, 5200);
    assert(fixture.midi_count == 8 && fixture.midi[7][2] == 2);
}

static void test_cc_ramp(void) {
    static McPage rejected;
    assert(!load_text(&rejected, "[key1]\nshort_dw1=[1][CCRamp][7][0][127][5][hold]\n"));
    assert(!load_text(&rejected, "[key1]\nshort_dw1=[1][CCRamp][7][0][127][500]\n"));
    start_text("[key1]\nshort_dw1=[1][CCRamp][7][0][100][1000][hold]\n"
               "[key2]\nshort_dw1=[1][CCRamp][8][100][0][1000][reset]\n"
               "[key3]\nshort_dw1=[1][CCRamp][9][0][100][1000][reverse]\n"
               "[key4]\nshort_up1=[1][CCRamp][10][0][4][100][hold] [1][CC][11][1]\n"
               "[key5]\nshort_dw1=[panic]\n[keyA]\nshort_dw1=[HID][delay][50][END] [1][CCRamp][12][0][100][1000][hold]\n");
    #define LAST fixture.midi[fixture.midi_count - 1]
    set_keys(MC_KEY_1, 10);
    assert(fixture.midi_count == 1 && LAST[1] == 7 && LAST[2] == 0);
    poll(MC_KEY_1, 526);
    assert(fixture.midi_count == 2 && LAST[2] == 50);
    poll(MC_KEY_1, 531);
    assert(fixture.midi_count == 2);
    set_keys(0, 600);
    const unsigned stopped = fixture.midi_count;
    poll(0, 900);
    assert(fixture.midi_count == stopped && LAST[2] == 57);

    set_keys(MC_KEY_2, 1000);
    assert(LAST[1] == 8 && LAST[2] == 100);
    poll(MC_KEY_2, 3000);
    assert(LAST[2] == 0);
    set_keys(0, 3100);
    assert(LAST[2] == 100 && !controller.ramps[0].command);

    set_keys(MC_KEY_3, 4000);
    poll(MC_KEY_3, 4516);
    assert(LAST[1] == 9 && LAST[2] == 50);
    poll(0, 4516);
    poll(0, 4531);
    poll(0, 4731);
    assert(LAST[2] == 29);
    set_keys(MC_KEY_3, 4740);
    poll(MC_KEY_3, 4856);
    assert(LAST[2] == 39);
    set_keys(0, 4900);
    poll(0, 6000);
    assert(LAST[2] == 0 && !controller.ramps[0].command);

    set_keys(MC_KEY_4, 7000);
    set_keys(0, 7050);
    assert(LAST[1] == 11);
    poll(0, 7200);
    assert(LAST[1] == 10 && LAST[2] == 4 && !controller.ramps[0].command);

    set_keys(MC_KEY_A, 8000);
    set_keys(0, 8020);
    const unsigned released = fixture.midi_count;
    poll(0, 8200);
    assert(fixture.midi_count == released);

    set_keys(MC_KEY_1, 9000);
    set_keys(MC_KEY_1 | MC_KEY_5, 9100);
    assert(!controller.ramps[0].command);
    #undef LAST
}

static void test_din_thru(void) {
    static McPage page;
    assert(!load_text(&page, "[GlobalSetup]\nmidithrough=[both]\n"));
    assert(load_text(&page, "[GlobalSetup]\nmidithrough=[all]\nmidithrough=[on]\n") && page.through && !page.din_through);
    start_text("[GlobalSetup]\nmidithrough=[all]\n");
    const uint8_t clock_and_cc[] = {0xb0, 7, 0xf8, 100};
    for (unsigned i = 0; i < sizeof(clock_and_cc); ++i) mc_controller_midi(&controller, MC_DIN, clock_and_cc[i]);
    assert(fixture.midi_count == 2 && fixture.midi[0][0] == 0xf8 && fixture.midi[1][2] == 100);
    input((uint8_t[]){0xb0, 7, 5}, 3);
    assert(fixture.midi_count == 3 && fixture.midi[2][2] == 5);
    start_text("[GlobalSetup]\nmidithrough=[on]\n");
    for (unsigned i = 0; i < sizeof(clock_and_cc); ++i) mc_controller_midi(&controller, MC_DIN, clock_and_cc[i]);
    assert(!fixture.midi_count);
}

static void test_long_sysex_thru(void) {
    uint8_t long_message[200] = {0xf0};
    for (unsigned i = 1; i < sizeof(long_message) - 1; ++i) long_message[i] = (uint8_t)(i & 0x7f);
    long_message[sizeof(long_message) - 1] = 0xf7;
    const char *const page = "[GlobalSetup]\nmidithrough=[on]\n[key1]\nshort_dw1=[1][CC][20][1]\n[key2]\nshort_dw1=[panic]\n";
    start_text(page);
    input(long_message, 100);
    assert(fixture.midi_count == 1 && fixture.length[0] == MC_SYSEX_CHUNK);
    set_keys(MC_KEY_1, 10);
    input((uint8_t[]){0xf8}, 1);
    assert(fixture.midi_count == 2 && fixture.midi[1][0] == 0xf8);
    input(long_message + 100, 100);
    uint8_t joined[256];
    unsigned used = 0;
    for (unsigned i = 0; i + 1 < fixture.midi_count; ++i) {
        if (fixture.midi[i][0] == 0xf8) continue;
        uint8_t packets[MC_USB_PACKET_MAX][4];
        assert(mc_midi_usb_packets(fixture.midi[i], fixture.length[i], packets) == (fixture.length[i] + 2) / 3);
        memcpy(joined + used, fixture.midi[i], fixture.length[i]);
        used += fixture.length[i];
    }
    assert(used == sizeof(long_message) && !memcmp(joined, long_message, used));
    assert(fixture.midi[fixture.midi_count - 1][1] == 20 && !controller.thru.cut);

    /* A sender that stops, a lost port, and a new status byte all close the message. */
    start_text(page);
    input(long_message, 100);
    poll(0, 999);
    assert(fixture.midi_count == 1);
    poll(0, 1000);
    assert(fixture.midi_count == 2 && fixture.midi[1][0] == 0xf7 && controller.thru.cut == 1);
    input(long_message + 100, 100);
    assert(fixture.midi_count == 2);
    input(long_message, 100);
    mc_controller_midi_reset(&controller, MC_USB);
    assert(fixture.midi_count == 4 && fixture.midi[3][0] == 0xf7 && controller.thru.cut == 2);
    input(long_message, 100);
    input((uint8_t[]){0xb0, 7, 9}, 3);
    assert(fixture.midi_count == 7 && fixture.midi[5][0] == 0xf7 && fixture.midi[6][2] == 9);
    input(long_message, 100);
    set_keys(MC_KEY_2, 2000);
    assert(fixture.midi[8][0] == 0xf7 && fixture.midi[9][0] == 0xb0);

    start_text(page);
    controller.platform.midi_room = no_room;
    input(long_message, sizeof(long_message));
    assert(fixture.midi_count == 1 && fixture.midi[0][0] == 0xf7 && controller.thru.cut == 1);

    start_text("");
    input(long_message, sizeof(long_message));
    assert(!fixture.midi_count && !controller.thru.cut);
}

static void test_midi_log(void) {
    start_text("[GlobalSetup]\ndisplay_midi_log=[on]\n[key1]\nshort_dw1=[1][CC][20][1]\n");
    input((uint8_t[]){0xf8, 0xc0, 5}, 3);
    set_keys(MC_KEY_1, 10);
    assert(!strcmp(fixture.view.midi_log[0].text, "<PC 5 / Ch 1") && !strcmp(fixture.view.midi_log[1].text, ">CC20 1 / Ch 1"));
    for (uint8_t i = 0; i < 5; ++i) input((uint8_t[]){0xb0, 7, i}, 3);
    poll(MC_KEY_1, 40);
    assert(!strcmp(fixture.view.midi_log[0].text, "<CC7 0 / Ch 1") && !strcmp(fixture.view.midi_log[4].text, "<CC7 4 / Ch 1"));
    start_text("");
    input((uint8_t[]){0xc0, 5}, 2);
    assert(!controller.view.midi_log[0].text[0]);
}

static void test_live_reports(void) {
    MidiCapture capture = {0};
    source_text = "[GlobalSetup]\nledbright=[100]\nexternalmidicontrol=[on]\nexternalmidicontrolch=[5]\n"
                  "[key1]\nledcolor0=[0x000000]\nledcolor1=[0xff8000][0xff8000][0x0000ff]\n";
    const McPlatform platform = {.context = &capture, .load_page = source_page, .midi = capture_route,
        .active_keys = MC_KEY_1 | MC_KEY_2};
    mc_controller_init(&controller, platform, 0, 0, 0);
    const uint8_t on[] = {0xf0, 0x7d, 'O', 'C', 3, 1, 0xf7}, off[] = {0xf0, 0x7d, 'O', 'C', 3, 0, 0xf7};
    poll(0, 10);
    assert(!capture.count);
    input(on, sizeof(on));
    poll(0, 11);
    assert(capture.count == 3 && capture.port == MC_USB && capture.length == 16 && capture.bytes[5] == 2);
    set_keys(MC_KEY_1, 40);
    poll(MC_KEY_1, 80);
    const uint8_t ring[] = {0xf0, 0x7d, 'O', 'C', 5, 1, 127, 64, 0, 127, 64, 0, 0, 0, 127, 0xf7};
    assert(capture.count == 5 && !memcmp(capture.bytes, ring, sizeof(ring)));
    set_keys(0, 100);
    poll(0, 140);
    const uint8_t state[] = {0xf0, 0x7d, 'O', 'C', 4, 0, 0, 0, 5, 100, 0xf7};
    assert(capture.count == 6 && !memcmp(capture.bytes, state, sizeof(state)));
    poll(0, 5100);
    set_keys(MC_KEY_1, 5200);
    poll(MC_KEY_1, 5300);
    assert(capture.count == 6);
    input(on, sizeof(on));
    poll(MC_KEY_1, 5301);
    assert(capture.count == 9);
    input(off, sizeof(off));
    set_keys(0, 5400);
    poll(0, 5500);
    assert(capture.count == 9);
}

static void test_identity(void) {
    MidiCapture capture = {0};
    source_text = "";
    McPlatform platform = {.context = &capture, .load_page = source_page, .midi = capture_route};
    const uint8_t request[] = {0xf0, 0x7d, 'O', 'C', 6, 0xf7};
    mc_controller_init(&controller, platform, 0, 0, 0);
    input(request, sizeof(request));
    assert(!capture.count);
    platform.identity = "10s;1.2.3;installed";
    mc_controller_init(&controller, platform, 0, 0, 0);
    input(request, sizeof(request));
    assert(capture.port == MC_USB && capture.length == 25 && capture.bytes[4] == 7);
    assert(!memcmp(capture.bytes + 5, platform.identity, 19) && capture.bytes[24] == 0xf7);
}

static void test_remote_and_page(void) {
    start(0, 0);
    poll(0, 0);
    assert(fixture.view.has_program && fixture.view.page->display_theme == MC_THEME_CLASSIC);
    const uint8_t rejected[] = {0xb0, 1, 1};
    input(rejected, sizeof(rejected));
    poll(0, 0);
    assert(!fixture.midi_count);
    const uint8_t rgb[] = {0xf0, 0, 4, 0x10, 0x0a, 0x7f, 0x50, 0, 0x7f, 0x50, 0, 0, 0, 0x55, 0xf7};
    input(rgb, sizeof(rgb));
    poll(0, 1);
    assert(fixture.view.leds[9][0] == 0xfea000 && fixture.view.leds[9][2] == 0x0000aa);
    const uint8_t step[] = {0xbf, 21, 2, 1, 1, 1, 3};
    input(step, sizeof(step));
    poll(0, 2);
    assert(fixture.midi_count == 1 && fixture.midi[0][1] == 12);
    set_keys(2, 10);
    poll(2, 75);
    assert(fixture.hid_count == 0);
    poll(2, 76);
    assert(fixture.hid_count == 1 && fixture.page == 1);
    assert(fixture.midi[1][0] == 0xf0 && fixture.length[1] == 4);
    assert(fixture.midi[2][0] == 0xc0 && fixture.midi[2][1] == 5);
    assert(!strcmp(fixture.view.midi_feedback, "PC 5 / Ch 1"));
    assert(!fixture.view.has_program && fixture.view.page->display_theme == MC_THEME_AMBER);
    const uint8_t invalid_page[] = {0xbf, 20, 2};
    input(invalid_page, sizeof(invalid_page));
    poll(2, 100);
    assert(fixture.view.page_error && fixture.view.page_index == 1);
    assert(fixture.view.page_error_slot == 2 && fixture.view.page_error_line == 2);
}

static void test_parser_strictness(void) {
    static McPage page;
    McParseReport report;
    const char *const rejected[] = {
        "[key1]\nshort_dw1=[HID][send][f0x5][END]\n",
        "[key1]\nshort_dw1=[HID][send][PN_0x1][END]\n",
        "[key1]\nledcolor1=[0x112233][0x112233][0x112233][0x112233]\n",
        "[GlobalSetup]\nwireless_2.4g=[maybe]\n",
        "[GlobalSetup]\ntapcountmin=[300]\n",
    };
    for (unsigned i = 0; i < sizeof(rejected) / sizeof(rejected[0]); ++i) {
        const char *text = rejected[i];
        mc_page_defaults(&page);
        assert(!mc_page_parse(&page, string_byte, &text, &report) && page.error_line == 2);
    }
    const char *text = "[GlobalSetup]\nwireless_2.4g=[on]\npc_group_0x3=[1][PC][1][-]\n[key1]\nledcolor0xa=[0x112233]\n";
    mc_page_defaults(&page);
    assert(mc_page_parse(&page, string_byte, &text, &report) && report.unknown == 2 && !page.error_line);
    assert(!page.pc_groups[3].first && !page.keys[0].color_set);
}

static void test_values_and_track(void) {
    start(0, 0);
    set_keys(4, 10);
    set_keys(0, 29);
    set_keys(4, 48);
    assert(fixture.midi_count == 2 && fixture.midi[0][2] == 127 && fixture.midi[1][2] == 0);
    set_keys(8, 70);
    assert(fixture.midi_count == 4 && fixture.midi[2][2] == 3 && fixture.midi[3][2] == 4);
    set_keys(16, 92);
    set_keys(32, 114);
    assert(fixture.tracks_saved == 1 && fixture.view.track_state == 0);
    set_keys(64, 136);
    poll(64, 157);
    assert(fixture.midi_count == 6 && fixture.midi[5][2] == 99);
    poll(64, 162);
    assert(fixture.view.track_state == 0);
}

static void test_empty_take(void) {
    const uint8_t record[] = {0xbf, 18, 127}, stop[] = {0xbf, 17, 127};
    start(0, 0);
    input(record, sizeof(record));
    assert(controller.view.track_state == MC_TRACK_RECORDING);
    poll(0, 50);
    input(stop, sizeof(stop));
    assert(controller.view.track_state == MC_TRACK_IDLE && !controller.view.track_unsaved);
    assert(!fixture.tracks_saved && !strcmp(controller.view.action, "Empty take"));
}

static void count_message(void *context, const uint8_t *bytes, unsigned length) {
    midi(context, MC_DIN, bytes, length);
}

static void test_midi_framing(void) {
    McMidiParser parser = {0};
    memset(&fixture, 0, sizeof(fixture));
    const uint8_t bytes[] = {1, 0x90, 63, 0xf8, 127, 65, 0, 0xf2, 1, 2, 46, 32,
                              0xf0, 0x01, 0x02, 0xf8, 0xf7};
    for (unsigned i = 0; i < sizeof(bytes); ++i) mc_midi_byte(&parser, bytes[i], count_message, &fixture);
    assert(fixture.midi_count == 6 && fixture.midi[0][0] == 0xf8);
    assert(fixture.midi[2][0] == 0x90 && fixture.midi[2][1] == 65 && fixture.midi[2][2] == 0);
    assert(fixture.midi[3][0] == 0xf2 && fixture.length[3] == 3);
    assert(fixture.midi[5][0] == 0xf0 && fixture.length[5] == 4);
    const uint8_t stray[] = {0xf7, 0xf4, 0xf5, 0xf6};
    for (unsigned i = 0; i < sizeof(stray); ++i) mc_midi_byte(&parser, stray[i], count_message, &fixture);
    assert(fixture.midi_count == 7 && fixture.midi[6][0] == 0xf6);
}

static void test_usb_packets(void) {
    uint8_t packets[MC_USB_PACKET_MAX][4];
    const uint8_t clock[] = {0xf8};
    assert(mc_midi_usb_packets(clock, sizeof(clock), packets) == 1);
    assert(packets[0][0] == 0x0f && packets[0][1] == 0xf8 && !packets[0][2]);
    const uint8_t sx[] = {0xf0, 0, 0x04, 0x10, 0x25, 0xf7};
    assert(mc_midi_usb_packets(sx, sizeof(sx), packets) == 2);
    assert(packets[0][0] == 4 && packets[0][1] == 0xf0 && packets[1][0] == 7 && packets[1][3] == 0xf7);
    const uint8_t short_sx[] = {0xf0, 0x01, 2, 3, 0xf7};
    assert(mc_midi_usb_packets(short_sx, sizeof(short_sx), packets) == 2);
    assert(packets[1][0] == 6 && packets[1][2] == 0xf7 && !packets[1][3]);
}

static void test_kemper(void) {
    McKemper k;
    uint8_t beacon[13];
    mc_kemper_init(&k, 100);
    assert(mc_kemper_tick(&k, 100, beacon) == sizeof(beacon));
    assert(beacon[4] == 2 && beacon[8] == 0x40 && beacon[10] == 0x23);
    const uint8_t sense[] = {0xf0, 0, 0x20, 0x33, 0, 0, 0x7e, 0, 0x7f, 0xf7};
    assert(mc_kemper_receive(&k, sense, sizeof(sense), 450) && k.connected);
    const uint8_t effect[] = {0xf0, 0, 0x20, 0x33, 0, 0, 1, 0, 0x32, 3, 0, 1, 0xf7};
    assert(mc_kemper_receive(&k, effect, sizeof(effect), 451) && k.effect_enabled == 1);
    const uint8_t tuner[] = {0xf0, 0, 0x20, 0x33, 0, 0, 1, 0, 0x7f, 0x7e, 0, 1, 0xf7};
    assert(mc_kemper_receive(&k, tuner, sizeof(tuner), 452) && k.tuner);
    const uint8_t pitch[] = {0xf0, 0, 0x20, 0x33, 0, 0, 1, 0, 0x7d, 0x54, 0, 57, 0xf7};
    assert(mc_kemper_receive(&k, pitch, sizeof(pitch), 453) && k.note == 9);
    assert(mc_kemper_tick(&k, 1950, beacon) == sizeof(beacon));
    assert(!k.connected && !k.tuner);
}

static bool player_page(void *context, unsigned number, McPage *page) {
    (void)context;
    return load_text(page, number == 0
        ? "[GlobalSetup]\npage_name=[Player]\nkemper_player=[on]\nmidithrough=[on]\n"
          "externalmidicontrol=[on]\n[key1]\nshort_dw1=[preset][1]\n"
        : "[GlobalSetup]\npage_name=[Regular MIDI]\n");
}

static void test_player_preset(void) {
    memset(&fixture, 0, sizeof(fixture));
    const McPlatform platform = {.context = &fixture, .has_page = page_exists, .load_page = player_page,
        .midi = midi, .show = show};
    mc_controller_init(&controller, platform, 0, 0, 0);
    poll(0, 0);
    assert(fixture.midi_count == 1 && fixture.midi[0][8] == 0x40 && fixture.view.page->kemper_player);
    assert(fixture.view.has_program);
    const uint8_t rig_name[] = {0xf0, 0, 0x20, 0x33, 2, 0x7f, 3, 0, 0, 1, 'T', 'e', 's', 't', 0, 0xf7};
    input(rig_name, sizeof(rig_name));
    poll(0, 2);
    assert(!strcmp(fixture.view.remote_name, "Test"));
    const unsigned before = fixture.midi_count;
    const uint8_t program[] = {0xc4, 9};
    input(program, sizeof(program));
    assert(fixture.midi_count == before + 1 && fixture.midi[before][0] == 0xc4);
    set_keys(1, 10);
    assert(fixture.view.page_index == 1 && !fixture.view.page->kemper_player && !fixture.view.remote_name[0]);
    input(rig_name, sizeof(rig_name));
    poll(1, 6000);
    assert(!fixture.view.remote_name[0] && fixture.midi_count == 2);
}

static bool bank_edge_page(void *context, unsigned number, McPage *page) {
    (void)context;
    (void)number;
    return load_text(page, "[key1]\nshort_dw1=[1][PC][3][-] [1][PC][bank_dec][-]\n"
        "[key2]\nshort_dw1=[1][PC][124][-] [1][PC][bank_inc][-]\n"
        "[key3]\nshort_dw1=[1][PC][8][-] [1][PC][bank_dec][-]\n");
}

static void test_bank_edges_keep_slot(void) {
    const struct { unsigned key; uint8_t first, second; } cases[] = {
        {MC_KEY_1, 3, 3}, {MC_KEY_2, 124, 124}, {MC_KEY_3, 8, 3}
    };
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        memset(&fixture, 0, sizeof(fixture));
        const McPlatform platform = {.context = &fixture, .has_page = page_exists, .load_page = bank_edge_page,
            .midi = midi, .show = show};
        mc_controller_init(&controller, platform, 0, 0, 0);
        set_keys(cases[i].key, 10);
        assert(fixture.midi_count == 2);
        assert(fixture.midi[0][1] == cases[i].first && fixture.midi[1][1] == cases[i].second);
    }
}

static bool kemper_pc_page(void *context, unsigned number, McPage *page) {
    (void)context;
    (void)number;
    return load_text(page, "[GlobalSetup]\nkemper_player=[on]\n[key1]\nshort_dw1=[1][PC][3][-]\n");
}

static void test_kemper_channel(void) {
    memset(&fixture, 0, sizeof(fixture));
    const McPlatform platform = {.context = &fixture, .has_page = page_exists, .load_page = kemper_pc_page,
        .midi = midi, .show = show};
    mc_controller_init(&controller, platform, 0, 0, 0);
    poll(0, 0);
    const uint8_t other_gear[] = {0xc4, 9};
    input(other_gear, sizeof(other_gear));
    poll(0, 1);
    assert(!controller.kemper.rig_known);
    const uint8_t bank[] = {0xb0, 32, 1}, rig[] = {0xc0, 2};
    input(bank, sizeof(bank));
    input(rig, sizeof(rig));
    poll(0, 2);
    assert(controller.kemper.rig == 130 && fixture.view.program == 130);
}

static bool kemper_banks_page(void *context, unsigned number, McPage *page) {
    (void)context;
    (void)number;
    return load_text(page, "[GlobalSetup]\nkemper_player=[on]\n[key1]\nshort_dw1=[1][PC][auto1][-]\n"
        "[key2]\nshort_dw1=[1][PC][bank_inc][-]\n[key3]\nshort_dw1=[1][PC][value_inc][-]\n"
        "[key4]\nshort_dw1=[1][PC][2][-]\n");
}

static void start_at_rig(uint8_t bank, uint8_t program) {
    memset(&fixture, 0, sizeof(fixture));
    const McPlatform platform = {.context = &fixture, .has_page = page_exists, .load_page = kemper_banks_page,
        .midi = midi, .show = show};
    mc_controller_init(&controller, platform, 0, 0, 0);
    poll(0, 0);
    const uint8_t rig[] = {0xb0, 32, bank, 0xc0, program};
    input(rig, sizeof(rig));
    fixture.midi_count = 0;
}

static void test_kemper_rig_changed_on_player(void) {
    const struct { uint8_t bank, program; unsigned key, rig; } relative[] = {
        {0, 52, MC_KEY_1, 51}, {0, 52, MC_KEY_2, 57}, {1, 2, MC_KEY_3, 131}
    };
    for (unsigned i = 0; i < sizeof(relative) / sizeof(relative[0]); ++i) {
        start_at_rig(relative[i].bank, relative[i].program);
        set_keys(relative[i].key, 10);
        assert(fixture.midi_count == 1 && fixture.midi[0][0] == 0xc0);
        assert(fixture.midi[0][1] == relative[i].rig % 128u && fixture.view.program == relative[i].rig);
    }
    start_at_rig(1, 2);
    set_keys(MC_KEY_4, 10);
    assert(fixture.midi_count == 2 && fixture.midi[0][1] == 32 && fixture.midi[0][2] == 0);
    assert(fixture.midi[1][0] == 0xc0 && fixture.midi[1][1] == 2);
    /* A reply without a Program Change keeps the rig the pedal just selected. */
    const uint8_t rig_name[] = {0xf0, 0, 0x20, 0x33, 2, 0x7f, 3, 0, 0, 1, 'T', 'e', 's', 't', 0, 0xf7};
    input(rig_name, sizeof(rig_name));
    poll(MC_KEY_4, 40);
    assert(fixture.view.program == 2);
}

static unsigned saved_rows;

static bool save_full_track(void *context, unsigned number, const McTrack *track, uint32_t duration) {
    (void)context;
    assert(number == 1 && duration >= 1);
    saved_rows = track->length;
    return true;
}

static void test_track_full(void) {
    memset(&fixture, 0, sizeof(fixture));
    saved_rows = 0;
    const McPlatform platform = {.context = &fixture, .has_page = page_exists, .load_page = page_load,
        .midi = midi, .show = show, .save_track = save_full_track};
    mc_controller_init(&controller, platform, 0, 0, 0);
    const uint8_t record[] = {0xbf, 18, 127};
    input(record, sizeof(record));
    assert(controller.view.track_state == MC_TRACK_RECORDING);
    for (unsigned i = 0; i < MC_TRACK_ROWS; ++i) {
        fixture.midi_count = 0;
        mc_controller_expression(&controller, 0, i % 2 ? 127 : 0);
        poll(0, 1 + i);
    }
    assert(controller.view.track_state == MC_TRACK_IDLE && saved_rows == MC_TRACK_ROWS - 1u);
    assert(!strcmp(controller.view.action, "Track full: saved"));
}

static void test_hid_number_row(void) {
    static McPage page;
    static const struct { const char *name; McHidOp op; } operations[] = {
        {"send", MC_HID_SEND}, {"press", MC_HID_PRESS}, {"release", MC_HID_RELEASE},
    };
    for (unsigned i = 0; i < sizeof(operations) / sizeof(operations[0]); ++i) {
        const char *op = operations[i].name;
        for (unsigned digit = 0; digit <= 9; ++digit) {
            char source[128];
            snprintf(source, sizeof(source),
                     "[key1]\nshort_dw1 = [HID][%s][%u][END] [HID][%s]['%u'][END]\n",
                     op, digit, op, digit);
            assert(load_text(&page, source));
            const uint8_t expected[9] = {0, 0, 0, digit ? 0x1d + digit : 0x27};
            const McList list = page.keys[0].events[0][MC_DOWN];
            assert(list.first && list.last && list.first != list.last);
            for (uint16_t index = list.first; index; index = page.commands[index].next) {
                const McCommand command = page.commands[index];
                assert(command.opcode == MC_CMD_HID && command.op == operations[i].op);
                assert(command.size == sizeof(expected));
                assert(!memcmp(page.payload + command.data, expected, sizeof(expected)));
            }
        }
    }

    assert(load_text(&page, "[key1]\nshort_dw1 = [HID][send][ctrl][0]['1'][PN_0][PN_1][END]\n"));
    const McCommand chord = page.commands[page.keys[0].events[0][MC_DOWN].first];
    const uint8_t expected[9] = {1, 0, 0, 0x27, 0x1e, 0x62, 0x59};
    assert(chord.op == MC_HID_SEND && chord.size == sizeof(expected));
    assert(!memcmp(page.payload + chord.data, expected, sizeof(expected)));
}

static void test_display_settings(void) {
    static McPage page;
    assert(load_text(&page, "[GlobalSetup]\npage_name=[Scene]\n"));
    assert(page.display_mode == MC_DISPLAY_AUTO && page.display_theme == MC_THEME_CLASSIC &&
           !page.display_battery && page.display_expression && !page.debug_power);
    assert(load_text(&page, "[GlobalSetup]\ndisplay_mode=[Action]\ndisplay_theme=[Amber]\n"
                            "display_battery=[on]\ndisplay_expression=[off]\n"));
    assert(page.display_mode == MC_DISPLAY_ACTION && page.display_theme == MC_THEME_AMBER &&
           page.display_battery && !page.display_expression);
    assert(load_text(&page, "[GlobalSetup]\ndisplay_mode=[program]\n"));
    assert(page.display_mode == MC_DISPLAY_PROGRAM);
    assert(load_text(&page, "[GlobalSetup]\ndisplay_battery=[off]\ndebug_power=[on]\n"));
    assert(!page.display_battery && page.debug_power);
    const char *invalid = "[GlobalSetup]\ndisplay_mode=[label]\ndisplay_theme=[blue]\n";
    McParseReport report;
    assert(!mc_page_parse(&page, string_byte, &invalid, &report) && report.errors == 2);
    const char *taps = "[GlobalSetup]\ntapcountMIN=[200]\ntapcountMAX=[100]\n";
    mc_page_defaults(&page);
    assert(!mc_page_parse(&page, string_byte, &taps, &report) && report.line == 3 && report.errors == 1);
    const char *group = "[GlobalSetup]\ndisplay_number_ABC=[xyz]\n";
    mc_page_defaults(&page);
    assert(mc_page_parse(&page, string_byte, &group, &report) && report.unknown == 1 && !page.display_group);
}

static bool picker_page_exists(void *context, unsigned page) {
    (void)context;
    return page == 0 || page == 2 || page == 4;
}

static bool picker_page_load(void *context, unsigned page, McPage *target) {
    (void)context;
    if (page == 0) return load_text(target,
        "[GlobalSetup]\npage_name=[Scene]\npage_load_cc=[1][102][0]\n"
        "[key5]\nlong1=[page_picker]\nlong_up1=[1][CC][81][127]\n"
        "[keyE]\nshort_dw1=[1][CC][80][127]\n");
    if (page == 4) return load_text(target,
        "[GlobalSetup]\npage_name=[Stomp]\npage_load_cc=[1][102][1]\n"
        "externalmidicontrol=[on]\nencoder_press=[midi]\n");
    return false;
}

static void test_page_picker(void) {
    memset(&fixture, 0, sizeof(fixture));
    fixture.page = 99;
    const McPlatform platform = {.context = &fixture, .has_page = picker_page_exists,
        .load_page = picker_page_load, .remember_page = page_remember, .midi = midi, .show = show};
    mc_controller_init(&controller, platform, 0, 0, 0);
    assert(!fixture.midi_count);
    mc_controller_notify_page(&controller, MC_DIN);
    assert(fixture.midi_count == 1 && !memcmp(fixture.midi[0], "\xb0\x66\x00", 3));

    mc_controller_encoder(&controller, 0, true);
    poll(0, 1);
    assert(fixture.view.menu_open && !fixture.view.picker_open);
    assert(fixture.view.menu_item == MC_MENU_PAGE_PICKER && fixture.midi_count == 1);
    mc_controller_encoder(&controller, 0, false);
    mc_controller_encoder(&controller, 0, true);
    poll(0, 2);
    assert(fixture.view.picker_open && fixture.view.picker_slot == 0 && fixture.midi_count == 1);
    mc_controller_encoder(&controller, 0, false);
    mc_controller_encoder(&controller, 0, true);
    poll(0, 3);
    assert(!fixture.view.menu_open && !fixture.view.picker_open && fixture.midi_count == 1);
    mc_controller_encoder(&controller, 0, false);

    set_keys(1u << 4, 10);
    poll(1u << 4, 1030);
    assert(!fixture.view.menu_open && fixture.view.picker_open && fixture.view.picker_slot == 0);
    assert(!strcmp(fixture.view.picker_name, "Scene"));
    set_keys(0, 1040);
    mc_controller_encoder(&controller, 1, false);
    poll(0, 1060);
    assert(fixture.view.picker_slot == 2 && !fixture.view.picker_valid);
    mc_controller_encoder(&controller, 0, true);
    poll(0, 1070);
    assert(fixture.view.picker_open && fixture.view.page_index == 0 && fixture.page == 99);
    mc_controller_encoder(&controller, 1, false);
    poll(0, 1080);
    assert(fixture.view.picker_slot == 4 && fixture.view.picker_valid);
    assert(!strcmp(fixture.view.picker_name, "Stomp") && fixture.midi_count == 1);

    set_keys(1u << 9, 1090);
    assert(!fixture.view.picker_open && fixture.view.page_index == 0);
    set_keys(0, 1110);
    assert(fixture.midi_count == 1 && fixture.page == 99);
    set_keys(1u << 4, 1150);
    poll(1u << 4, 2170);
    assert(fixture.view.picker_open);
    mc_controller_encoder(&controller, -1, false);
    assert(controller.view.picker_slot == 4);
    mc_controller_encoder(&controller, 0, true);
    poll(1u << 4, 2180);
    assert(!fixture.view.picker_open && fixture.view.page_index == 4 && fixture.page == 4);
    set_keys(0, 2200);
    assert(fixture.midi_count == 2 && !memcmp(fixture.midi[1], "\xb0\x66\x01", 3));
    assert(!strcmp(fixture.view.midi_feedback, "CC102 1 / Ch 1"));
    mc_controller_encoder(&controller, 1, false);
    assert(fixture.midi_count == 3 && fixture.midi[2][1] == 43);
    mc_controller_encoder(&controller, 0, true);
    assert(!controller.view.menu_open && !controller.view.picker_open && fixture.midi_count == 4 &&
           !memcmp(fixture.midi[3], "\xb0\x28\x7f", 3));

    const uint8_t select_page[] = {0xbf, 20, 0};
    input(select_page, sizeof(select_page));
    poll(0, 2230);
    assert(fixture.view.page_index == 0 && fixture.page == 0);
    assert(fixture.midi_count == 5 && !memcmp(fixture.midi[4], "\xb0\x66\x00", 3));
}

static bool compact_demo_page(void *context, unsigned page, McPage *target) {
    if (page > 1) return false;
    const uint16_t active = ((Fixture *)context)->active_keys;
    const McMenuControls controls = active & MC_KEY_A ? MC_MENU_FOUR_SWITCH : MC_MENU_TAP_HOLD;
    mc_page_demo(target, page, active, controls);
    return true;
}

static void test_compact_menu(void) {
    const uint16_t nano = MC_KEY_1 | MC_KEY_2 | MC_KEY_A | MC_KEY_B;
    const uint16_t mini = nano | MC_KEY_3 | MC_KEY_C;
    const McPlatform base = {.context = &fixture, .menu_controls = MC_MENU_FOUR_SWITCH, .no_expression = true,
        .has_page = page_exists,
        .load_page = compact_demo_page, .remember_page = page_remember, .midi = midi, .show = show};
    for (unsigned model = 0; model < 2; ++model) {
        memset(&fixture, 0, sizeof(fixture));
        McPlatform platform = base;
        platform.active_keys = fixture.active_keys = model ? mini : nano;
        mc_controller_init(&controller, platform, 0, 0, 0);
        uint32_t now = 10;
        for (unsigned i = 0; i < MC_KEYS; ++i) {
            const uint16_t key = (uint16_t)(1u << i);
            if (!(platform.active_keys & key)) continue;
            const unsigned message = fixture.midi_count;
            set_keys(key, now);
            assert(fixture.view.held_keys == key);
            set_keys(0, now + 20);
            assert(fixture.midi_count == message + 1 && fixture.midi[message][0] == 0xc0 &&
                   fixture.midi[message][1] == i);
            now += 40;
        }
        const unsigned messages_before_menu = fixture.midi_count;
        set_keys(MC_KEY_B, now);
        poll(MC_KEY_B, now + 1050);
        assert(fixture.view.menu_open && fixture.view.menu_item == MC_MENU_PAGE_PICKER);
        assert(!mc_view_menu_has_item(&fixture.view, MC_MENU_EXP_CALIBRATION));
        assert(!mc_view_menu_has_item(&fixture.view, MC_MENU_WIRELESS));
        now += 1080;
        set_keys(0, now);
        set_keys(MC_KEY_1, now + 20);
        assert(fixture.view.menu_item == MC_MENU_TRACK_START);
        set_keys(0, now + 40);
        set_keys(MC_KEY_2, now + 60);
        assert(fixture.view.menu_item == MC_MENU_PAGE_PICKER);
        set_keys(0, now + 80);
        set_keys(MC_KEY_A, now + 100);
        assert(fixture.view.picker_open);
        set_keys(0, now + 120);
        set_keys(MC_KEY_B, now + 140);
        assert(!fixture.view.picker_open && fixture.view.menu_open);
        set_keys(0, now + 160);
        set_keys(MC_KEY_A, now + 180);
        assert(fixture.view.picker_open);
        set_keys(0, now + 200);
        set_keys(MC_KEY_2, now + 220);
        assert(fixture.view.picker_slot == 1 && fixture.view.picker_valid);
        set_keys(0, now + 240);
        set_keys(MC_KEY_A, now + 260);
        assert(fixture.view.page_index == 1 && !fixture.view.menu_open && !fixture.view.picker_open);
        set_keys(0, now + 280);

        set_keys(MC_KEY_B, now + 300);
        poll(MC_KEY_B, now + 1350);
        assert(fixture.view.menu_open);
        set_keys(0, now + 1370);
        set_keys(MC_KEY_2, now + 1390);
        assert(fixture.view.menu_item == MC_MENU_USB_SETUP);
        set_keys(0, now + 1410);
        set_keys(MC_KEY_A, now + 1430);
        assert(fixture.view.setup_requested);
        assert(fixture.midi_count == messages_before_menu);
    }
}

static void key_gesture(uint16_t key, uint32_t duration, uint32_t *now) {
    set_keys(key, *now);
    set_keys(0, *now + duration);
    *now += duration + 20;
}

static void test_menu_scroll_window(void) {
    McView view = {.radio_available = true, .track_unsaved = true, .jack_inputs = true};
    assert(mc_view_menu_count(&view) == MC_MENU_COUNT);
    const unsigned first_rows[MC_MENU_COUNT] = {0, 0, 0, 0, 1, 2, 3, 4, 4, 4};
    for (unsigned i = 0; i < MC_MENU_COUNT; ++i) {
        view.menu_item = (McMenuItem)i;
        assert(mc_view_menu_position(&view) == i);
        assert(mc_view_menu_first_row(&view, 6) == first_rows[i]);
    }

    view.no_expression = true;
    view.track_unsaved = view.jack_inputs = false;
    view.menu_item = MC_MENU_USB_SETUP;
    assert(mc_view_menu_position(&view) == 1);
    view.menu_item = MC_MENU_WIRELESS;
    assert(mc_view_menu_position(&view) == 5 && mc_view_menu_first_row(&view, 6) == 0);
}

static void test_segment_menu(void) {
    for (unsigned model = 0; model < 2; ++model) {
        memset(&fixture, 0, sizeof(fixture));
        fixture.active_keys = MC_KEY_1 | (model ? MC_KEY_2 : 0);
        const McPlatform platform = {.context = &fixture, .active_keys = fixture.active_keys,
            .menu_controls = MC_MENU_TAP_HOLD, .no_expression = true, .has_page = page_exists,
            .load_page = compact_demo_page, .midi = midi, .show = show};
        mc_controller_init(&controller, platform, 0, 0, 0);
        uint32_t now = 10;
        key_gesture(MC_KEY_1, 40, &now);
        assert(fixture.midi_count == 1 && fixture.midi[0][0] == 0xc0 && fixture.midi[0][1] == 0);
        key_gesture(MC_KEY_2, 40, &now);
        const unsigned messages = model ? 2 : 1;
        assert(fixture.midi_count == messages);
        if (model) assert(fixture.midi[1][0] == 0xc0 && fixture.midi[1][1] == 1);

        set_keys(MC_KEY_1, now);
        poll(MC_KEY_1, now + 1100);
        assert(fixture.view.menu_open);
        set_keys(0, now + 1150);
        now += 1170;
        assert(fixture.view.menu_item == MC_MENU_PAGE_PICKER && !fixture.view.picker_open);

        key_gesture(MC_KEY_1, 800, &now);
        assert(fixture.view.picker_open && fixture.view.picker_slot == 0);
        key_gesture(MC_KEY_1, 50, &now);
        assert(fixture.view.picker_slot == 1 && fixture.view.picker_valid);
        key_gesture(MC_KEY_1, 2100, &now);
        assert(!fixture.view.picker_open && fixture.view.menu_open && fixture.view.page_index == 0);
        key_gesture(MC_KEY_1, 800, &now);
        key_gesture(MC_KEY_1, 50, &now);
        key_gesture(MC_KEY_1, 800, &now);
        assert(!fixture.view.menu_open && fixture.view.page_index == 1);

        mc_controller_toggle_menu(&controller);
        assert(controller.view.menu_open);
        if (model) {
            key_gesture(MC_KEY_2, 40, &now);
            assert(!fixture.view.menu_open);
            mc_controller_toggle_menu(&controller);
        }
        mc_controller_toggle_menu(&controller);
        assert(!controller.view.menu_open);
        mc_controller_toggle_menu(&controller);
        key_gesture(MC_KEY_1, 50, &now);
        assert(fixture.view.menu_item == MC_MENU_USB_SETUP);
        key_gesture(MC_KEY_1, 800, &now);
        assert(fixture.view.setup_requested && fixture.midi_count == messages);
    }
}

static bool feedback_page(void *context, unsigned page, McPage *target) {
    (void)context;
    return page == 0 && load_text(target,
        "[keyA]\nshort_dw1_name=[Scene A]\nshort_dw1=[1][CC][74][127]\n"
        "[key1]\nshort_dw1=[HID][delay][100][END] [16][PC][12][-]\n"
        "[key2]\nshort_dw1=[SysEX][01][02][END]\n"
        "[keyE]\nshort_dw1=[1][CC][80][127]\nshort_up1=[1][CC][80][0]\n");
}

static void test_runtime_calibration_and_midi_feedback(void) {
    memset(&fixture, 0, sizeof(fixture));
    const McPlatform platform = {.context = &fixture, .load_page = feedback_page,
                                 .midi = midi, .show = show};
    char summary[32];
    const uint8_t sysex[] = {0xf0, 0x00, 0x04, 0x10, 0x01, 0xf7};
    mc_midi_summary(summary, sizeof(summary), sysex, sizeof(sysex));
    assert(!strcmp(summary, "SysEx 6B F0 00 04..."));
    mc_controller_init(&controller, platform, 0, 0, 0);
    set_keys(1u << 5, 10);
    assert(!strcmp(fixture.view.action, "Scene A"));
    assert(!strcmp(fixture.view.midi_feedback, "CC74 127 / Ch 1"));
    set_keys(0, 50);
    mc_controller_expression(&controller, 0, 127);
    poll(0, 90);
    assert(fixture.midi_count == 2 && !strcmp(fixture.view.midi_feedback, "CC74 127 / Ch 1"));

    set_keys(1u << 0, 100);
    assert(!fixture.view.midi_feedback[0]);
    poll(1u << 0, 250);
    assert(fixture.midi_count == 3 && !strcmp(fixture.view.midi_feedback, "PC 12 / Ch 16"));
    set_keys(0, 270);
    set_keys(1u << 1, 310);
    assert(fixture.midi_count == 4 && !strcmp(fixture.view.midi_feedback, "SysEx F0 01 02 F7"));
    set_keys(0, 350);
    poll(0, 3400);
    assert(!fixture.view.midi_feedback[0]);

    mc_controller_encoder(&controller, 0, true);
    mc_controller_encoder(&controller, 0, false);
    mc_controller_encoder(&controller, 0, true);
    mc_controller_encoder(&controller, 1, false);
    assert(controller.view.picker_open && controller.view.picker_slot == 0);
    set_keys(1u << 9, 3410);
    assert(controller.view.menu_open && !controller.view.picker_open && fixture.midi_count == 4);
    set_keys(0, 3430);
    mc_controller_encoder(&controller, -1, false);
    assert(controller.view.menu_item == MC_MENU_TRACK_START);
    mc_controller_encoder(&controller, -1, false);
    assert(controller.view.menu_item == MC_MENU_TAP_LED);
    mc_controller_encoder(&controller, -1, false);
    assert(controller.view.menu_item == MC_MENU_MIDI_CLOCK);
    mc_controller_encoder(&controller, -1, false);
    assert(controller.view.menu_item == MC_MENU_USB_SETUP);
    mc_controller_encoder(&controller, 1, false);
    mc_controller_encoder(&controller, 1, false);
    mc_controller_encoder(&controller, 1, false);
    mc_controller_encoder(&controller, 1, false);
    assert(controller.view.menu_item == MC_MENU_PAGE_PICKER);
    mc_controller_encoder(&controller, 1, false);
    assert(controller.view.menu_item == MC_MENU_EXP_CALIBRATION);
    mc_controller_encoder(&controller, 0, true);
    assert(controller.view.calibration_open && !controller.view.picker_open && !controller.view.menu_open);
    mc_controller_expression(&controller, 0, 0);
    mc_controller_encoder(&controller, 1, false);
    set_keys(1u << 5, 3450);
    set_keys(1u << 9, 3490);
    assert(fixture.midi_count == 4 && controller.view.expression_value == 100);
    mc_controller_close_calibration(&controller, 1u << 9, false);
    set_keys(0, 3530);
    assert(!fixture.view.calibration_open && fixture.view.page_index == 0 && fixture.midi_count == 4);
    set_keys(1u << 9, 3570);
    assert(fixture.midi_count == 5 && !strcmp(fixture.view.midi_feedback, "CC80 127 / Ch 1"));
    set_keys(0, 3610);
    assert(fixture.midi_count == 6 && !strcmp(fixture.view.midi_feedback, "CC80 0 / Ch 1"));

    mc_controller_encoder(&controller, 0, true);
    assert(controller.view.menu_open);
    set_keys(1u << 9, 3640);
    set_keys(0, 3680);
    assert(!controller.view.menu_open && !controller.view.picker_open && fixture.midi_count == 6);
}

static void test_usb_setup_menu(void) {
    start(0, 0);
    set_keys(1u << 4, 10);
    set_keys(0, 40);
    assert(controller.view.track_state);
    mc_controller_encoder(&controller, 0, true);
    mc_controller_encoder(&controller, -1, false);
    mc_controller_encoder(&controller, -1, false);
    mc_controller_encoder(&controller, -1, false);
    mc_controller_encoder(&controller, -1, false);
    assert(controller.view.menu_item == MC_MENU_USB_SETUP);
    mc_controller_encoder(&controller, 0, true);
    assert(controller.view.menu_open && !controller.view.setup_requested);

    const uint8_t stop_recording[] = {0xbf, 17, 127};
    input(stop_recording, sizeof(stop_recording));
    assert(!controller.view.track_state && fixture.tracks_saved == 1);

    controller.view.setup_missing = true;
    mc_controller_encoder(&controller, 0, false);
    mc_controller_encoder(&controller, 0, true);
    assert(controller.view.menu_open && !controller.view.setup_requested);

    controller.view.setup_missing = false;
    mc_controller_encoder(&controller, 0, false);
    mc_controller_encoder(&controller, 0, true);
    assert(controller.view.setup_requested);
}

static bool tempo_page(void *context, unsigned page, McPage *target) {
    (void)context;
    return page == 1 && load_text(target,
        "[GlobalSetup]\npage_name=[Tempo]\nexp1_min=[127]\nexp1_max=[0]\n"
        "[keyE]\nledmode=[tap]\nshort_dw1_name=[Tap tempo]\nshort_dw1=[1][CC][30][127]\n"
        "[keyA]\nshort_dw1=[1][CC][31][autotap]\n"
        "[keyD]\nledmode=[tap]\nshort_up1=[1][CC][80][127]\nlong1=[1][CC][81][127]\n");
}

static bool remote_tempo_page(void *context, unsigned page, McPage *target) {
    (void)context;
    return page == 0 && load_text(target,
        "[GlobalSetup]\nexternalmidicontrol=[on]\nexternalmidicontrolch=[16]\nledbright=[100]\n"
        "[keyE]\nledmode=[tap]\nledcolor0=[0x804020]\nledcolor1=[0x804020]\n"
        "short_up1=[1][CC][80][127]\n");
}

static void test_remote_tempo(void) {
    memset(&fixture, 0, sizeof(fixture));
    const McPlatform platform = {.context = &fixture, .load_page = remote_tempo_page,
        .midi = midi, .show = show};
    mc_controller_init(&controller, platform, 0, 0, 0);
    const uint8_t short_release[] = {0xbf, 10, 3};
    poll(0, 1000);
    input(short_release, sizeof(short_release));
    poll(0, 1010);
    assert(!fixture.view.bpm && fixture.midi_count == 1);
    poll(0, 1500);
    input(short_release, sizeof(short_release));
    poll(0, 1510);
    assert(fixture.view.bpm == 120 && fixture.midi_count == 2);
    assert(!memcmp(fixture.midi[1], "\xb0\x50\x7f", 3));
    poll(0, 1599);
    assert(fixture.view.leds[9][0] == 0x804020);
    poll(0, 1600);
    assert(fixture.view.leds[9][0] == 0x0f0703);
    poll(0, 2000);
    assert(fixture.view.leds[9][0] == 0x804020 && fixture.midi_count == 2);
    mc_controller_set_settings(&controller, (McSettings){.tap_led = MC_TAP_LED_OFF});
    poll(0, 2099);
    assert(fixture.view.leds[9][0] == 0x804020);
    poll(0, 2100);
    assert(fixture.view.leds[9][0] == 0);
    poll(0, 2500);
    assert(fixture.view.leds[9][0] == 0x804020 && fixture.midi_count == 2);
}

static void test_expression_calibration(void) {
    const McExpressionCalibration uncalibrated = {0};
    const McExpressionCalibration increasing = {650, 3200};
    const McExpressionCalibration decreasing = {2000, 1744};
    assert(!mc_expression_calibrated(uncalibrated));
    assert(!mc_expression_calibrated((McExpressionCalibration){2000, 1745}));
    assert(!mc_expression_calibrated((McExpressionCalibration){4100, 3000}));
    assert(mc_expression_calibrated(increasing) && mc_expression_calibrated(decreasing));
    assert(mc_expression_value(uncalibrated, 32) == 0);
    assert(mc_expression_value(uncalibrated, 2048) == 64);
    assert(mc_expression_value(uncalibrated, 4063) == 127);
    assert(mc_expression_value(increasing, 400) == 0);
    assert(mc_expression_value(increasing, 1925) == 64);
    assert(mc_expression_value(increasing, 3300) == 127);
    assert(mc_expression_value(decreasing, 2000) == 0);
    assert(mc_expression_value(decreasing, 1872) == 64);
    assert(mc_expression_value(decreasing, 1744) == 127);
    assert(mc_expression_value(decreasing, 1750) == 127);

    McExpressionFilter input = {0};
    unsigned value;
    assert(!mc_expression_sample(&input, decreasing, 2000, &value));
    for (unsigned i = 0; i < 30; ++i)
        assert(!mc_expression_sample(&input, decreasing, 1997 + i % 7, &value));
    for (unsigned i = 0; i < 80; ++i) mc_expression_sample(&input, decreasing, 1744, &value);
    assert(input.moved && value == 127);

    memset(&fixture, 0, sizeof(fixture));
    const McPlatform platform = {.context = &fixture, .load_page = tempo_page, .midi = midi, .show = show};
    mc_controller_init(&controller, platform, 1, 0, 0);
    mc_controller_expression(&controller, 0, value);
    poll(0, 1);
    assert(fixture.view.expression_input == 1 && fixture.view.expression_value == 100);
    assert(fixture.midi_count == 1 && fixture.midi[0][2] == 0);
    for (unsigned i = 0; i < 80; ++i) mc_expression_sample(&input, decreasing, 2000, &value);
    assert(value == 0);
    mc_controller_expression(&controller, 0, value);
    poll(0, 2);
    assert(fixture.view.expression_input == 1 && fixture.view.expression_value == 0);
    assert(fixture.midi_count == 2 && fixture.midi[1][2] == 127);
}

static void test_expression_presence(void) {
    McExpressionPresence presence = {0};
    const McExpressionProbe open = {100, 100, 4000, 4000};
    const McExpressionProbe pedal = {1500, 1500, 1840, 1840};
    const McExpressionProbe charging = {1160, 1020, 2240, 2420};
    for (unsigned drift = 0; drift < 1000; ++drift)
        assert(!mc_expression_presence(&presence, (McExpressionProbe){drift, drift, 4000, 4000}));
    assert(!mc_expression_presence(&presence, pedal));
    assert(!mc_expression_presence(&presence, open));
    assert(!mc_expression_presence(&presence, pedal));
    assert(!mc_expression_presence(&presence, charging));
    assert(!mc_expression_presence(&presence, pedal));
    assert(mc_expression_presence(&presence, pedal));
    assert(mc_expression_presence(&presence, (McExpressionProbe){1000, 1000, 3300, 3300}));
    assert(!mc_expression_presence(&presence, charging));
    const McExpressionProbe at_toe = {3900, 3900, 4070, 4070};
    assert(!mc_expression_presence(&presence, at_toe));
    assert(mc_expression_presence(&presence, at_toe));

    memset(&fixture, 0, sizeof(fixture));
    const McPlatform platform = {.context = &fixture, .load_page = tempo_page, .midi = midi, .show = show};
    mc_controller_init(&controller, platform, 1, 0, 0);
    mc_controller_expression(&controller, 1, 32);
    mc_controller_expression(&controller, 0, 127);
    poll(0, 1);
    assert(fixture.view.expression_input == 1 && fixture.view.expression_value == 100);
    mc_controller_expression_lost(&controller, 0);
    poll(0, 2);
    assert(fixture.view.expression_input == 2 && fixture.view.expression_value == 25);
    mc_controller_expression_lost(&controller, 1);
    poll(0, 3);
    assert(!fixture.view.expression_input && !fixture.view.expression_value);
    assert(fixture.midi_count == 2);
    mc_controller_expression(&controller, 0, 127);
    assert(fixture.midi_count == 3 && fixture.midi[2][2] == 0);
}

static void test_boot_fallback_expression_and_tempo(void) {
    memset(&fixture, 0, sizeof(fixture));
    const McPlatform platform = {.context = &fixture, .has_page = page_exists, .load_page = tempo_page,
        .midi = midi, .show = show};
    mc_controller_init(&controller, platform, 2, 0, 0);
    poll(0, 0);
    assert(fixture.view.page_error && fixture.view.page_index == 1);
    assert(!fixture.view.expression_input && !fixture.view.bpm);
    mc_controller_expression(&controller, 0, 32);
    poll(0, 1);
    assert(fixture.view.expression_input == 1 && fixture.view.expression_value == 25);
    assert(fixture.midi_count == 1 && fixture.midi[0][2] == 95);
    mc_controller_expression(&controller, 1, 127);
    mc_controller_expression(&controller, 0, 32);
    poll(0, 2);
    assert(fixture.view.expression_input == 2 && fixture.view.expression_value == 100);
    assert(fixture.midi_count == 2);
    set_keys(1u << 9, 10);
    assert(fixture.view.bpm == 0 && fixture.midi[2][1] == 30);
    set_keys(0, 45);
    set_keys(1u << 9, 510);
    assert(fixture.view.bpm == 120 && fixture.midi[3][1] == 30);
    set_keys(0, 545);
    set_keys(1u << 5, 1000);
    set_keys(0, 1040);
    assert(fixture.midi_count == 4);
    set_keys(1u << 5, 1400);
    assert(fixture.view.bpm == 150 && fixture.midi_count == 5 && fixture.midi[4][1] == 31);
    set_keys(0, 1450);
    set_keys(1u << 8, 1500);
    set_keys(0, 1550);
    assert(fixture.midi_count == 6 && fixture.midi[5][1] == 80);
    set_keys(1u << 8, 2050);
    assert(fixture.view.bpm == 150);
    poll(1u << 8, 3066);
    set_keys(0, 3100);
    assert(fixture.view.bpm == 150 && fixture.midi_count == 7 && fixture.midi[6][1] == 81);
}

static bool thru_page(void *context, unsigned page, McPage *target) {
    (void)context;
    return page == 0 && load_text(target,
        "[GlobalSetup]\nmidithrough=[on]\nexternalmidicontrol=[on]\nwireless_2.4g=[on]\n"
        "[key1]\nshort_dw1=[SysEx][0x7e][0x7f][0x06][0x01][END]\n");
}

static void test_midi_routes(void) {
    MidiCapture capture = {0};
    const McPlatform platform = {.context = &capture, .load_page = thru_page, .midi = capture_route};
    mc_controller_init(&controller, platform, 0, 0, 0);
    const uint8_t sysex[] = {0xf0, 0x7e, 0x7f, 6, 1, 0xf7};
    set_keys(1, 10);
    assert(capture.count == 2 && capture.port == MC_DIN && capture.length == sizeof(sysex));
    assert(!memcmp(capture.bytes, sysex, sizeof(sysex)));
    for (unsigned i = 0; i < sizeof(sysex); ++i) mc_controller_midi(&controller, MC_DIN, sysex[i]);
    assert(capture.count == 3 && capture.port == MC_USB && capture.length == sizeof(sysex));
    assert(!memcmp(capture.bytes, sysex, sizeof(sysex)));
    input(sysex, sizeof(sysex));
    assert(capture.count == 4 && capture.port == MC_DIN);
    const uint8_t cc[] = {0xb0, 80, 127};
    input(cc, sizeof(cc));
    assert(capture.count == 5 && capture.port == MC_DIN && !memcmp(capture.bytes, cc, sizeof(cc)));
    for (unsigned i = 0; i < sizeof(cc); ++i) mc_controller_midi(&controller, MC_DIN, cc[i]);
    assert(capture.count == 6 && capture.port == MC_USB && !memcmp(capture.bytes, cc, sizeof(cc)));
    const uint8_t led[] = {0xf0, 0, 4, 0x10, 1, 127, 0, 0, 127, 0, 0, 127, 0, 0, 0xf7};
    input(led, sizeof(led));
    assert(capture.count == 6 && controller.keys[0].rgb_override);
    const uint8_t running_data[] = {81, 127};
    mc_controller_midi_reset(&controller, MC_USB);
    input(running_data, sizeof(running_data));
    assert(capture.count == 6);
    for (unsigned i = 0; i < sizeof(running_data); ++i)
        mc_controller_midi(&controller, MC_DIN, running_data[i]);
    assert(capture.count == 7 && capture.port == MC_USB && capture.bytes[1] == 81);
}

static void open_wireless_menu(void) {
    mc_controller_encoder(&controller, 0, false);
    mc_controller_encoder(&controller, 0, true);
    mc_controller_encoder(&controller, -1, false);
    assert(controller.view.menu_item == MC_MENU_WIRELESS);
    mc_controller_encoder(&controller, 0, true);
    assert(controller.view.setting_open);
}

static void test_wireless_menu_and_routes(void) {
    MidiCapture capture = {0};
    McPlatform platform = {.context = &capture, .load_page = thru_page, .midi = capture_route};
    mc_controller_init(&controller, platform, 0, 0, 0);
    mc_controller_set_settings(&controller, (McSettings){.wireless = true});
    assert(!controller.view.settings.wireless && mc_view_menu_count(&controller.view) == MC_MENU_COUNT - 2 - MC_JACKS);

    platform.radio_available = true;
    mc_controller_init(&controller, platform, 0, 0, 0);
    assert(mc_view_menu_count(&controller.view) == MC_MENU_COUNT - 1 - MC_JACKS);
    assert(mc_view_midi_port(&controller.view) == MC_DIN);
    open_wireless_menu();
    assert(!controller.view.setting_choice);
    mc_controller_encoder(&controller, 1, false);
    mc_controller_encoder(&controller, 0, true);
    assert(!controller.view.menu_open && mc_view_midi_port(&controller.view) == MC_RADIO);

    set_keys(1, 10);
    assert(capture.count == 2 && capture.port == MC_RADIO && capture.bytes[0] == 0xf0);
    const uint8_t cc[] = {0xb0, 80, 127};
    input(cc, sizeof(cc));
    assert(capture.count == 3 && capture.port == MC_RADIO);
    for (unsigned i = 0; i < sizeof(cc); ++i) mc_controller_midi(&controller, MC_DIN, cc[i]);
    assert(capture.count == 3);
    for (unsigned i = 0; i < sizeof(cc); ++i) mc_controller_midi(&controller, MC_RADIO, cc[i]);
    assert(capture.count == 4 && capture.port == MC_USB && !memcmp(capture.bytes, cc, sizeof(cc)));
    const uint8_t led[] = {0xf0, 0, 4, 0x10, 1, 127, 0, 0, 127, 0, 0, 127, 0, 0, 0xf7};
    for (unsigned i = 0; i < sizeof(led); ++i) mc_controller_midi(&controller, MC_RADIO, led[i]);
    assert(capture.count == 4 && controller.keys[0].rgb_override);

    open_wireless_menu();
    assert(controller.view.setting_choice == 1);
    mc_controller_encoder(&controller, 1, false);
    mc_controller_encoder(&controller, 0, true);
    assert(!controller.view.menu_open && mc_view_midi_port(&controller.view) == MC_DIN);
    input(cc, sizeof(cc));
    assert(capture.count == 5 && capture.port == MC_DIN);

    open_wireless_menu();
    mc_controller_encoder(&controller, 1, false);
    mc_controller_encoder(&controller, 0, true);
    mc_controller_midi(&controller, MC_RADIO, 81);
    mc_controller_midi(&controller, MC_RADIO, 127);
    assert(capture.count == 5); /* Running status from the old route was cleared. */
    mc_controller_init(&controller, platform, 0, 0, 0);
    assert(mc_view_midi_port(&controller.view) == MC_DIN);
}

static void test_midi_queue_overload(void) {
    const uint8_t note_on[] = {0x90, 60, 100}, note_off[] = {0x90, 60, 0};
    assert(!mc_midi_is_release(note_on, sizeof(note_on)));
    assert(mc_midi_is_release(note_off, sizeof(note_off)));
    assert(mc_midi_is_release((uint8_t[]){0x80, 60, 90}, 3));
    assert(mc_midi_is_release((uint8_t[]){0xb0, 64, 63}, 3));
    assert(!mc_midi_is_release((uint8_t[]){0xb0, 64, 64}, 3));
    for (unsigned usb = 0; usb < 2; ++usb) {
        const unsigned reserve = MC_PANIC_MESSAGES + MC_RELEASE_RESERVE;
        uint8_t storage[(128 + MC_PANIC_MESSAGES + MC_RELEASE_RESERVE) * 4];
        McMidiQueue queue = {.data = storage, .capacity = usb ? 128 + reserve : 512 + 3 * reserve,
            .stride = usb ? 4 : 1};
        const uint8_t usb_on[] = {0x09, 0x90, 60, 100}, usb_off[] = {0x09, 0x90, 60, 0};
        const unsigned units = usb ? 1u : 3u;
        const unsigned normal = (queue.capacity - 1u) / units - MC_PANIC_MESSAGES - MC_RELEASE_RESERVE;
        const uint8_t *on = usb ? usb_on : note_on, *off = usb ? usb_off : note_off;
        const unsigned byte_offset = usb;
        for (unsigned i = 0; i <= normal; ++i) mc_midi_queue_send(&queue, on, units, false);
        assert(queue.dropped == 1);
        for (unsigned i = 0; i < MC_RELEASE_RESERVE; ++i) mc_midi_queue_send(&queue, off, units, true);
        assert(queue.dropped == 1);
        mc_midi_queue_panic(&queue);
        assert(!queue.panic_pending);
        mc_midi_queue_panic(&queue);
        assert(queue.panic_pending);
        for (unsigned i = 0; i < normal + MC_RELEASE_RESERVE; ++i) {
            const uint8_t *expected = i < normal ? on : off;
            for (unsigned unit = 0; unit < units; ++unit) {
                assert(!memcmp(mc_midi_queue_front(&queue), expected + unit * queue.stride, queue.stride));
                mc_midi_queue_pop(&queue);
            }
        }
        mc_midi_queue_panic(&queue);
        assert(!queue.panic_pending);
        for (unsigned i = 0; i < 2 * MC_PANIC_MESSAGES; ++i) {
            uint8_t expected[4] = {0x0b};
            mc_midi_panic_message(i % MC_PANIC_MESSAGES, expected + byte_offset);
            for (unsigned unit = 0; unit < units; ++unit) {
                assert(!memcmp(mc_midi_queue_front(&queue), expected + unit * queue.stride, queue.stride));
                mc_midi_queue_pop(&queue);
            }
        }
        assert(!mc_midi_queue_front(&queue));
        mc_midi_queue_clear(&queue);
        assert(queue.dropped == 1);
    }
}

static void read_diagnostics(void *context, uint32_t counters[MC_MIDI_PLATFORM_COUNTERS]) {
    (void)context;
    const uint32_t snapshot[] = {1, 129, 16384, UINT32_MAX};
    memcpy(counters, snapshot, sizeof(snapshot));
}

static void test_midi_diagnostics(void) {
    MidiCapture capture = {0};
    const McPlatform platform = {.context = &capture, .load_page = thru_page, .midi = capture_route,
        .midi_diagnostics = read_diagnostics};
    mc_controller_init(&controller, platform, 0, 0, 0);
    controller.dropped_jobs = 2;
    controller.thru.cut = 3;
    const uint8_t request[] = {0xf0, 0x7d, 'O', 'C', 1, 0xf7};
    input(request, sizeof(request));
    const uint8_t reply[] = {0xf0, 0x7d, 'O', 'C', 2, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0,
                             0, 0, 1, 0, 0, 127, 127, 127, 127, 15, 2, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0xf7};
    assert(capture.count == 1 && capture.port == MC_USB && capture.length == sizeof(reply));
    assert(!memcmp(capture.bytes, reply, sizeof(reply)));
}

static void test_clock_timing(void) {
    McClock clock = {.mode = MC_CLOCK_SEND_DIN};
    const uint32_t started = UINT32_MAX - 2000u;
    assert(mc_clock_poll(&clock, started));
    for (unsigned i = 1; i <= 240; ++i) {
        const uint32_t due = started + i * 500000u / 24u;
        assert(!mc_clock_poll(&clock, due - 1u));
        assert(mc_clock_poll(&clock, due));
        assert(!mc_clock_poll(&clock, due));
    }
    assert(mc_clock_bpm(&clock) == 120 && mc_clock_beat_lit(&clock));
    const uint32_t stalled = started + 5300000u;
    assert(mc_clock_poll(&clock, stalled));
    assert(!mc_clock_poll(&clock, stalled));
    assert(!mc_clock_poll(&clock, stalled + 20000u));
    assert(mc_clock_poll(&clock, stalled + 20834u));

    clock.local_beat_us = 400000;
    assert(mc_clock_bpm(&clock) == 150);
    mc_clock_set_mode(&clock, MC_CLOCK_FOLLOW_USB);
    assert(mc_clock_bpm(&clock) == 0);
    for (unsigned i = 0; i <= 12; ++i) {
        assert(!mc_clock_poll(&clock, started + (i / 2u) * 41667u));
        mc_clock_receive(&clock, 0xf8);
    }
    assert(mc_clock_bpm(&clock) == 120);
    const uint32_t last = clock.now_us;
    assert(!mc_clock_poll(&clock, last + 499999u) && mc_clock_bpm(&clock) == 120);
    assert(!mc_clock_poll(&clock, last + 500000u) && mc_clock_bpm(&clock) == 0);
    assert(!mc_clock_beat_lit(&clock) && clock.local_beat_us == 400000);
    for (unsigned i = 0; i <= 12; ++i) {
        mc_clock_poll(&clock, last + 510000u + i * 16667u);
        mc_clock_receive(&clock, 0xf8);
    }
    assert(mc_clock_bpm(&clock) == 150);
    mc_clock_receive(&clock, 0xfa);
    mc_clock_receive(&clock, 0xf8);
    assert(mc_clock_beat_lit(&clock));
    const uint32_t beat = clock.now_us;
    mc_clock_poll(&clock, beat + 80000u);
    assert(mc_clock_beat_lit(&clock));
    mc_clock_poll(&clock, beat + 80001u);
    assert(!mc_clock_beat_lit(&clock));
}

static void test_clock_pulse_width(void) {
    assert(mc_tempo_pulse_us(0) == 0);
    assert(mc_tempo_pulse_us(3000000) == 100000);
    assert(mc_tempo_pulse_us(500000) == 100000);
    assert(mc_tempo_pulse_us(250000) == 50000);
    assert(mc_tempo_pulse_us(120000) == 25000);

    McClock clock = {.mode = MC_CLOCK_SEND_DIN, .local_beat_us = 250000};
    mc_clock_poll(&clock, 0);
    mc_clock_poll(&clock, 49999);
    assert(mc_clock_beat_lit(&clock));
    mc_clock_poll(&clock, 50000);
    assert(!mc_clock_beat_lit(&clock));
    clock.local_beat_us = 500000;
    mc_clock_poll(&clock, 70000);
    assert(!mc_clock_beat_lit(&clock));
}

typedef struct {
    unsigned ticks[MC_PORTS], transports;
    McSettings saved;
    bool writable;
} ClockFixture;

static void capture_clock(void *context, McPort port, const uint8_t *bytes, unsigned length) {
    ClockFixture *capture = context;
    if (length != 1) return;
    if (bytes[0] == 0xf8) ++capture->ticks[port];
    if (bytes[0] >= 0xfa && bytes[0] <= 0xfc) ++capture->transports;
}

static bool save_setting(void *context, McSetting setting, unsigned value) {
    ClockFixture *capture = context;
    if (!capture->writable) return false;
    if (setting == MC_SETTING_CLOCK) capture->saved.clock_mode = (McClockMode)value;
    else if (setting == MC_SETTING_TAP_LED) capture->saved.tap_led = (McTapLedMode)value;
    else if (setting == MC_SETTING_TRACK_START) capture->saved.track_start = (McTrackStart)value;
    else if (setting == MC_SETTING_JACK_1) capture->saved.jacks[0] = (McJackMode)value;
    else if (setting == MC_SETTING_JACK_2) capture->saved.jacks[1] = (McJackMode)value;
    return true;
}

static void encoder_at(uint32_t now, int delta, bool pressed) {
    controller.now = now;
    mc_controller_encoder(&controller, delta, pressed);
}

static void test_jack_menu_and_encoder_only(void) {
    ClockFixture fixture = {.writable = true};
    const McPlatform platform = {.context = &fixture, .load_page = thru_page, .save_setting = save_setting,
        .active_keys = MC_KEY_1 | MC_KEY_2 | MC_KEY_3 | MC_KEY_4, .menu_controls = MC_MENU_ENCODER_ONLY,
        .jack_inputs = true};
    mc_controller_init(&controller, platform, 0, 0, 0);
    assert(controller.view.settings.jacks[0] == MC_JACK_SWITCH);
    assert(mc_view_menu_has_item(&controller.view, MC_MENU_JACK_2));

    encoder_at(10, 0, true);
    assert(controller.view.menu_open && controller.view.menu_item == MC_MENU_PAGE_PICKER);
    encoder_at(20, 0, false);
    assert(controller.view.menu_open && !controller.view.picker_open);
    encoder_at(30, 1, false);
    encoder_at(31, 1, false);
    assert(controller.view.menu_item == MC_MENU_JACK_1);
    encoder_at(40, 0, true);
    assert(!controller.view.setting_open);
    encoder_at(50, 0, false);
    assert(controller.view.setting_open && controller.view.setting_choice == MC_JACK_SWITCH);
    encoder_at(60, 1, false);
    encoder_at(61, 1, false);
    encoder_at(70, 0, true);
    encoder_at(80, 0, false);
    assert(!controller.view.menu_open && fixture.saved.jacks[0] == MC_JACK_EXPRESSION);
    assert(controller.view.settings.jacks[0] == MC_JACK_EXPRESSION && controller.view.settings.jacks[1] == MC_JACK_SWITCH);

    encoder_at(100, 0, true);
    encoder_at(110, 0, false);
    encoder_at(120, 0, true);
    encoder_at(819, 0, true);
    assert(controller.view.menu_open);
    encoder_at(820, 0, true);
    assert(!controller.view.menu_open);
    encoder_at(900, 0, false);
    assert(!controller.view.menu_open);

    /* Switch inputs cannot back out of the menu on an encoder-only board. */
    encoder_at(1000, 0, true);
    encoder_at(1010, 0, false);
    set_keys(MC_KEY_2, 1100);
    set_keys(0, 1200);
    assert(controller.view.menu_open);

    McView view = {0};
    assert(!mc_view_menu_has_item(&view, MC_MENU_JACK_1));
}

static void test_board_back_key(void) {
    ClockFixture fixture = {0};
    const McPlatform platform = {.context = &fixture, .load_page = thru_page, .back_key = MC_KEY_D,
        .active_keys = MC_KEY_1 | MC_KEY_2 | MC_KEY_3 | MC_KEY_4 | MC_KEY_A | MC_KEY_B | MC_KEY_C | MC_KEY_D};
    mc_controller_init(&controller, platform, 0, 0, 0);
    encoder_at(10, 0, true);
    encoder_at(20, 0, false);
    assert(controller.view.menu_open);
    set_keys(MC_KEY_E, 100);
    set_keys(0, 200);
    assert(controller.view.menu_open);
    set_keys(MC_KEY_D, 300);
    set_keys(0, 400);
    assert(!controller.view.menu_open);
}

static bool clock_page(void *context, unsigned page, McPage *target) {
    (void)context;
    return page < 2 && load_text(target,
        "[GlobalSetup]\nmidithrough=[on]\nexternalmidicontrol=[on]\nexternalmidicontrolch=[16]\nledbright=[100]\n"
        "[keyE]\nledmode=[tap]\nledcolor0=[0x804020]\nledcolor1=[0x804020]\n"
        "short_dw1=[1][CC][80][127]\n");
}

static void test_wireless_clock(void) {
    ClockFixture capture = {0};
    const McPlatform platform = {.context = &capture, .load_page = clock_page,
        .midi = capture_clock, .radio_available = true};
    mc_controller_init(&controller, platform, 0, 0, 0);
    McSettings settings = {.clock_mode = MC_CLOCK_SEND_DIN, .wireless = true};
    mc_controller_set_settings(&controller, settings);
    mc_controller_clock_poll(&controller, 1000);
    assert(capture.ticks[MC_RADIO] == 1 && !capture.ticks[MC_USB] && !capture.ticks[MC_DIN]);
    settings.clock_mode = MC_CLOCK_SEND_BOTH;
    mc_controller_set_settings(&controller, settings);
    mc_controller_clock_poll(&controller, 21833);
    assert(capture.ticks[MC_RADIO] == 2 && capture.ticks[MC_USB] == 1 && !capture.ticks[MC_DIN]);
    settings.clock_mode = MC_CLOCK_FOLLOW_DIN;
    mc_controller_set_settings(&controller, settings);
    mc_controller_midi(&controller, MC_DIN, 0xf8);
    assert(!controller.clock.input_seen);
    for (unsigned i = 0; i <= 12; ++i) {
        mc_controller_clock_poll(&controller, 50000 + 20833 * i);
        mc_controller_midi(&controller, MC_RADIO, 0xf8);
    }
    assert(controller.clock.input_seen && mc_clock_bpm(&controller.clock) == 120);
    assert(capture.ticks[MC_USB] == 14); /* Followed wireless ticks still reach USB thru. */
    settings.wireless = false;
    mc_controller_set_settings(&controller, settings);
    assert(!controller.clock.input_seen);
    mc_controller_midi(&controller, MC_RADIO, 0xf8);
    assert(!controller.clock.input_seen);
    mc_controller_midi(&controller, MC_DIN, 0xf8);
    assert(controller.clock.input_seen);
}

static void test_global_clock(void) {
    ClockFixture capture = {0};
    const McPlatform platform = {.context = &capture, .load_page = clock_page,
        .has_page = page_exists, .midi = capture_clock, .save_setting = save_setting};
    mc_controller_init(&controller, platform, 0, 0, 0);
    mc_controller_midi(&controller, MC_USB, 0xf8);
    assert(capture.ticks[MC_DIN] == 1 && !controller.view.bpm);

    mc_controller_encoder(&controller, 0, true);
    mc_controller_encoder(&controller, -1, false);
    mc_controller_encoder(&controller, -1, false);
    mc_controller_encoder(&controller, -1, false);
    mc_controller_encoder(&controller, 0, true);
    assert(controller.view.setting_open && controller.view.setting_choice == MC_CLOCK_OFF);
    mc_controller_encoder(&controller, 1, false);
    mc_controller_encoder(&controller, 0, true);
    assert(controller.view.setting_open && controller.view.setting_save_failed && capture.saved.clock_mode == MC_CLOCK_OFF);
    set_keys(1u << 9, 20);
    set_keys(0, 40);
    assert(controller.view.menu_open && !controller.view.setting_open);
    capture.writable = true;
    mc_controller_encoder(&controller, 0, false);
    mc_controller_encoder(&controller, 0, true);
    mc_controller_encoder(&controller, 1, false);
    mc_controller_encoder(&controller, 0, true);
    assert(!controller.view.menu_open && capture.saved.clock_mode == MC_CLOCK_SEND_USB);

    mc_controller_clock_poll(&controller, 100000u);
    mc_controller_midi(&controller, MC_USB, 0xf8);
    mc_controller_midi(&controller, MC_DIN, 0xf8);
    assert(capture.ticks[MC_USB] == 1 && capture.ticks[MC_DIN] == 1 && controller.view.bpm == 120);
    const uint8_t page[] = {0xbf, 20, 1};
    input(page, sizeof(page));
    poll(0, 108);
    assert(controller.view.page_index == 1 && controller.view.settings.clock_mode == MC_CLOCK_SEND_USB);

    mc_controller_encoder(&controller, 0, false);
    mc_controller_encoder(&controller, 0, true);
    mc_controller_encoder(&controller, -1, false);
    mc_controller_encoder(&controller, -1, false);
    mc_controller_encoder(&controller, 0, true);
    assert(controller.view.setting_open && controller.view.setting_choice == MC_TAP_LED_DIM);
    mc_controller_encoder(&controller, 1, false);
    mc_controller_encoder(&controller, 0, true);
    assert(!controller.view.setting_open && capture.saved.tap_led == MC_TAP_LED_OFF);
    assert(controller.view.settings.clock_mode == MC_CLOCK_SEND_USB);
    mc_controller_clock_poll(&controller, 120832u);
    assert(capture.ticks[MC_USB] == 1);
    mc_controller_clock_poll(&controller, 120833u);
    assert(capture.ticks[MC_USB] == 2);
    poll(0, 121);
    assert(controller.view.leds[9][0] == 0x804020);

    set_keys(1u << 9, 200);
    set_keys(0, 240);
    set_keys(1u << 9, 600);
    mc_controller_clock_poll(&controller, 620000u);
    assert(controller.view.bpm == 150 && !capture.transports);
    poll(1u << 9, 620);
    assert(!controller.view.leds[9][0]);
    mc_controller_set_settings(&controller, (McSettings){.clock_mode = MC_CLOCK_SEND_BOTH, .tap_led = MC_TAP_LED_OFF});
    mc_controller_clock_poll(&controller, 620001u);
    assert(capture.ticks[MC_USB] == 4 && capture.ticks[MC_DIN] == 2);

    mc_controller_set_settings(&controller, (McSettings){.clock_mode = MC_CLOCK_FOLLOW_USB});
    for (unsigned i = 0; i <= 12; ++i) {
        mc_controller_clock_poll(&controller, 700000u + i * 20833u);
        mc_controller_midi(&controller, MC_DIN, 0xf8);
        mc_controller_midi(&controller, MC_USB, 0xf8);
    }
    mc_controller_clock_poll(&controller, 950000u);
    assert(controller.view.bpm == 120 && capture.ticks[MC_USB] == 4 && capture.ticks[MC_DIN] == 15);
    mc_controller_midi_reset(&controller, MC_USB);
    mc_controller_clock_poll(&controller, 950001u);
    assert(controller.view.bpm == 0);

    mc_controller_set_settings(&controller, (McSettings){.clock_mode = MC_CLOCK_FOLLOW_DIN, .tap_led = MC_TAP_LED_OFF});
    for (unsigned i = 0; i <= 12; ++i) {
        mc_controller_clock_poll(&controller, 1000000u + i * 16667u);
        mc_controller_midi(&controller, MC_DIN, 0xf8);
    }
    mc_controller_clock_poll(&controller, 1200010u);
    assert(controller.view.bpm == 150 && capture.ticks[MC_USB] == 17 && !capture.transports);
    mc_controller_clock_poll(&controller, 1700010u);
    assert(controller.view.bpm == 0);

    mc_controller_encoder(&controller, 0, false);
    mc_controller_encoder(&controller, 0, true);
    mc_controller_encoder(&controller, -1, false);
    assert(controller.view.menu_item == MC_MENU_TRACK_START);
    mc_controller_encoder(&controller, 0, true);
    assert(controller.view.setting_open && controller.view.setting_choice == MC_TRACK_START_IMMEDIATE);
    mc_controller_encoder(&controller, 1, false);
    mc_controller_encoder(&controller, 0, true);
    assert(!controller.view.menu_open && capture.saved.track_start == MC_TRACK_START_NEXT_BEAT);
    assert(controller.view.settings.clock_mode == MC_CLOCK_FOLLOW_DIN && controller.view.settings.tap_led == MC_TAP_LED_OFF);
}

static void test_track_clock_start(void) {
    const uint8_t play[] = {0xbf, 16, 127};
    const uint8_t stop[] = {0xbf, 17, 127};
    start(0, 0);
    mc_controller_set_settings(&controller, (McSettings){.clock_mode = MC_CLOCK_SEND_USB,
        .track_start = MC_TRACK_START_NEXT_BEAT});
    mc_controller_clock_poll(&controller, 0);
    poll(0, 0);
    mc_controller_clock_poll(&controller, 20833);
    poll(0, 20);
    set_keys(1u << 6, 25); /* B starts the track. */
    assert(fixture.view.track_state == MC_TRACK_QUEUED);
    for (unsigned i = 2; i < 24; ++i) {
        const uint32_t at = i * 500000u / 24u;
        mc_controller_clock_poll(&controller, at);
        poll(1u << 6, at / 1000u);
        assert(fixture.view.track_state == MC_TRACK_QUEUED && !fixture.midi_count);
    }
    mc_controller_clock_poll(&controller, 500000);
    poll(1u << 6, 500);
    assert(fixture.view.track_state == MC_TRACK_PLAYING && !fixture.midi_count);
    poll(0, 504);
    assert(!fixture.midi_count);
    poll(0, 505);
    assert(fixture.midi_count == 1 && fixture.midi[0][2] == 99);
    poll(0, 510);
    assert(fixture.view.track_state == MC_TRACK_IDLE);

    start(0, 0);
    mc_controller_set_settings(&controller, (McSettings){.clock_mode = MC_CLOCK_FOLLOW_DIN,
        .track_start = MC_TRACK_START_NEXT_BEAT});
    input(play, sizeof(play));
    mc_controller_clock_poll(&controller, 500000);
    mc_controller_midi(&controller, MC_USB, 0xf8); /* Wrong port. */
    poll(0, 500);
    assert(fixture.view.track_state == MC_TRACK_QUEUED && !fixture.midi_count);
    input(stop, sizeof(stop));
    mc_controller_midi(&controller, MC_DIN, 0xf8);
    poll(0, 500);
    assert(fixture.view.track_state == MC_TRACK_IDLE && !fixture.midi_count);

    input(play, sizeof(play));
    mc_controller_clock_poll(&controller, 520000);
    mc_controller_midi(&controller, MC_DIN, 0xf8);
    poll(0, 520);
    assert(fixture.view.track_state == MC_TRACK_QUEUED && !fixture.midi_count);
    mc_controller_clock_poll(&controller, 1020000); /* Host goes silent. */
    poll(0, 1020);
    assert(fixture.view.track_state == MC_TRACK_QUEUED);
    mc_controller_midi(&controller, MC_DIN, 0xfa);
    poll(0, 1020);
    assert(fixture.view.track_state == MC_TRACK_QUEUED);
    mc_controller_midi(&controller, MC_DIN, 0xf8);
    poll(0, 1020);
    assert(fixture.view.track_state == MC_TRACK_PLAYING && !fixture.midi_count);
    mc_controller_midi_reset(&controller, MC_DIN);
    poll(0, 1025);
    assert(fixture.midi_count == 1 && fixture.midi[0][2] == 99);

    input(play, sizeof(play));
    poll(0, 1030);
    assert(fixture.view.track_state == MC_TRACK_QUEUED);
    mc_controller_set_settings(&controller, (McSettings){.track_start = MC_TRACK_START_NEXT_BEAT});
    poll(0, 1031);
    assert(fixture.view.track_state == MC_TRACK_IDLE);
    input(play, sizeof(play));
    poll(0, 1031);
    assert(fixture.view.track_state == MC_TRACK_PLAYING); /* Clock Off falls back to immediate. */
    poll(0, 1036);
    assert(fixture.midi_count == 2 && fixture.midi[1][2] == 99);
}

static void ignore_midi(void *context, McPort port, const uint8_t *bytes, unsigned length) {
    (void)context;
    (void)port;
    (void)bytes;
    (void)length;
}

static bool long_sysex_page(void *context, unsigned page, McPage *target) {
    (void)context;
    static char text[512];
    int used = snprintf(text, sizeof(text), "[GlobalSetup]\nexternalmidicontrol=[on]\nexternalmidicontrolch=[16]\n"
                        "[key1]\nshort_dw1=[SysEx]");
    for (unsigned i = 0; i < MC_MIDI_MAX - 2u; ++i) used += snprintf(text + used, sizeof(text) - (size_t)used, "[1]");
    snprintf(text + used, sizeof(text) - (size_t)used, "[END]\n");
    return page == 0 && load_text(target, text);
}

static void test_track_pool(void) {
    McTrack track;
    mc_track_clear(&track);
    uint8_t sysex[MC_MIDI_MAX] = {0xf0, [MC_MIDI_MAX - 1] = 0xf7};
    for (unsigned i = 0; i < MC_TRACK_POOL / MC_MIDI_MAX; ++i) assert(mc_track_append(&track, i, sysex, sizeof(sysex)));
    assert(!mc_track_append(&track, 99, sysex, 4) && track.pool_used == MC_TRACK_POOL);
    assert(mc_track_append(&track, 99, sysex, 3) && mc_track_bytes(&track, track.length - 1)[0] == 0xf0);
    assert(!mc_track_append(&track, 99, sysex, MC_MIDI_MAX + 1u));
    assert(mc_track_bytes(&track, 1)[MC_MIDI_MAX - 1] == 0xf7);

    /* A recording of long messages stops when the pool fills, before the rows do. */
    memset(&fixture, 0, sizeof(fixture));
    saved_rows = 0;
    const McPlatform platform = {.context = &fixture, .load_page = long_sysex_page, .midi = ignore_midi,
        .save_track = save_full_track};
    mc_controller_init(&controller, platform, 0, 0, 0);
    const uint8_t record[] = {0xbf, 18, 127};
    input(record, sizeof(record));
    assert(controller.view.track_state == MC_TRACK_RECORDING);
    for (unsigned i = 0; controller.view.track_state == MC_TRACK_RECORDING && i < MC_TRACK_ROWS; ++i) {
        set_keys(1, 100 + i * 40);
        set_keys(0, 120 + i * 40);
    }
    assert(controller.view.track_state == MC_TRACK_IDLE && saved_rows == MC_TRACK_POOL / MC_MIDI_MAX);
    assert(!strcmp(controller.view.action, "Track full: saved"));
}

static bool load_loop_track(void *context, unsigned number, McTrack *track) {
    (void)context;
    assert(number == 1);
    return mc_track_append(track, 0, (const uint8_t[]){0x90, 60, 100}, 3) &&
           mc_track_append(track, 500, (const uint8_t[]){0xb0, 7, 99}, 3) && mc_track_append(track, 2000, NULL, 0);
}

static void loop_clock_pulse(uint32_t *at, uint32_t period) {
    *at += period;
    mc_controller_clock_poll(&controller, *at);
    mc_controller_midi(&controller, MC_USB, 0xf8);
    poll(0, *at / 1000u);
}

static bool loop_record_page(void *context, unsigned page, McPage *target) {
    (void)context;
    (void)page;
    return load_text(target, "[GlobalSetup]\nexternalmidicontrol=[on]\nexternalmidicontrolch=[16]\n"
        "[key1]\nshort_dw1=[timeengine][record_loop]\n[key2]\nshort_dw1=[1][CC][20][42]\n");
}

static bool save_fixed_take(void *context, unsigned number, const McTrack *track, uint32_t duration) {
    assert(number == 1 && track->length == 1 && duration > 0);
    assert(mc_track_bytes(track, 0)[1] == 20 && mc_track_bytes(track, 0)[2] == 42);
    assert(track->rows[0].at == duration / 2);
    ++((Fixture *)context)->tracks_saved;
    return true;
}

static void test_fixed_loop_recording(void) {
    const uint8_t arm[] = {0xbf, 1, 1}, event[] = {0xbf, 2, 1};
    const McPlatform platform = {.context = &fixture, .load_page = loop_record_page,
        .midi = midi, .save_track = save_fixed_take};
    memset(&fixture, 0, sizeof(fixture));
    mc_controller_init(&controller, platform, 0, 0, 0);
    mc_controller_set_settings(&controller, (McSettings){.clock_mode = MC_CLOCK_FOLLOW_USB,
        .track_start = MC_TRACK_LOOP_2_BARS});
    uint32_t at = 0;
    input(arm, sizeof(arm));
    input(event, sizeof(event));
    poll(0, 0);
    assert(controller.view.track_state == MC_TRACK_ARMED && !controller.track.length);
    loop_clock_pulse(&at, 20833);
    assert(controller.view.track_state == MC_TRACK_RECORDING);
    for (unsigned i = 0; i < MC_CLOCK_TICKS_PER_BAR; ++i) loop_clock_pulse(&at, 15000);
    input(event, sizeof(event));
    poll(0, at / 1000u);
    for (unsigned i = 1; i < MC_CLOCK_TICKS_PER_BAR; ++i) loop_clock_pulse(&at, 30000);
    assert(!fixture.tracks_saved && controller.view.track_state == MC_TRACK_RECORDING);
    loop_clock_pulse(&at, 30000);
    assert(fixture.tracks_saved == 1 && controller.view.track_state == MC_TRACK_IDLE);
    input(arm, sizeof(arm));
    poll(0, at / 1000u);
    mc_controller_midi(&controller, MC_USB, 0xfa);
    loop_clock_pulse(&at, 20833);
    input(event, sizeof(event));
    mc_controller_midi(&controller, MC_USB, 0xfc);
    assert(fixture.tracks_saved == 1 && controller.view.track_state == MC_TRACK_IDLE);
}

static void open_take_menu(void) {
    mc_controller_encoder(&controller, 0, false);
    mc_controller_encoder(&controller, 0, true);
    mc_controller_encoder(&controller, -1, false);
    assert(controller.view.menu_item == MC_MENU_TRACK_TAKE);
    mc_controller_encoder(&controller, 0, true);
    assert(controller.view.setting_open && !controller.view.setting_choice);
}

static void test_deferred_track_save(void) {
    const uint8_t record[] = {0xbf, 18, 127}, stop[] = {0xbf, 17, 127};
    start(0, 0);
    mc_controller_set_settings(&controller, (McSettings){.clock_mode = MC_CLOCK_SEND_USB});
    set_keys(MC_KEY_1 << 4, 10);
    set_keys(0, 40);
    input(stop, sizeof(stop));
    assert(!fixture.tracks_saved && controller.view.track_unsaved && controller.track.length == 1);
    input(record, sizeof(record));
    assert(controller.view.track_state == MC_TRACK_IDLE && controller.track.length == 1);
    open_take_menu();
    mc_controller_encoder(&controller, 0, false);
    mc_controller_encoder(&controller, 0, true);
    assert(controller.view.track_unsaved && !fixture.tracks_saved);
    mc_controller_set_settings(&controller, (McSettings){.clock_mode = MC_CLOCK_OFF});
    fixture.fail_track_save = true;
    mc_controller_encoder(&controller, 0, false);
    mc_controller_encoder(&controller, 0, true);
    assert(controller.view.track_unsaved && controller.view.setting_save_failed && !fixture.tracks_saved);
    fixture.fail_track_save = false;
    mc_controller_encoder(&controller, 0, false);
    mc_controller_encoder(&controller, 0, true);
    assert(!controller.view.track_unsaved && fixture.tracks_saved == 1 && !controller.view.menu_open);

    const uint8_t arm[] = {0xbf, 1, 1}, event[] = {0xbf, 2, 1};
    const McPlatform platform = {.context = &fixture, .load_page = loop_record_page,
        .midi = midi, .save_track = save_fixed_take};
    mc_controller_init(&controller, platform, 0, 0, 0);
    mc_controller_set_settings(&controller, (McSettings){.clock_mode = MC_CLOCK_SEND_USB,
        .track_start = MC_TRACK_LOOP_1_BAR});
    input(arm, sizeof(arm));
    poll(0, 0);
    for (unsigned tick = 0; tick <= MC_CLOCK_TICKS_PER_BAR; ++tick) {
        const uint32_t at = tick ? controller.clock.next_tick_us : 1u;
        mc_controller_clock_poll(&controller, at);
        if (tick == MC_CLOCK_TICKS_PER_BAR / 2u) input(event, sizeof(event));
        poll(0, at / 1000u);
    }
    assert(controller.view.track_unsaved && controller.track.length == 1 && fixture.tracks_saved == 1);
    open_take_menu();
    mc_controller_encoder(&controller, 1, false);
    mc_controller_encoder(&controller, 0, true);
    assert(!controller.view.track_unsaved && fixture.tracks_saved == 1 && !controller.view.menu_open);
}

static bool scene_page(void *context, unsigned page, McPage *target) {
    (void)context;
    (void)page;
    return load_text(target, "[GlobalSetup]\nledbright=[100]\nledselectlowlight=[off]\n"
        "externalmidicontrol=[on]\nexternalmidicontrolch=[1]\n"
        "[key1]\nledmode=[select]\nledcolor1=[0x00ff00]\nfeedback=[PC][1][4]\nshort_dw1=[1][PC][4][-]\n"
        "[key2]\nledmode=[select]\nledcolor1=[0xff0000]\nfeedback=[PC][1][5]\nshort_dw1=[1][PC][5][-]\n"
        "[key3]\nledmode=[select1]\nledcolor1=[0xff0000]\n"
        "[keyA]\nkeytimes=[2]\nledcolor0=[0]\nledcolor1=[0xffffff]\nfeedback=[CC][1][6][0][127]\n"
        "short_up1=[1][CC][6][127]\nshort_up2=[1][CC][6][0]\n"
        "[keyB]\nshort_dw1=[HID][delay][60000][END] [1][NT][64][127]\n"
        "[keyE]\nlong1=[panic]\n");
}

static void test_scene_feedback_and_panic(void) {
    memset(&fixture, 0, sizeof(fixture));
    const McPlatform platform = {.context = &fixture, .load_page = scene_page, .midi = midi};
    mc_controller_init(&controller, platform, 0, 0, 0);
    const uint8_t pc[] = {0xc0, 4}, other_pc[] = {0xc0, 5}, wrong_channel[] = {0xc1, 4};
    const uint8_t cc[] = {0xb0, 6, 127}, intermediate[] = {0xb0, 6, 63}, off[] = {0xb0, 6, 0};
    set_keys(MC_KEY_3, 20);
    set_keys(0, 40);
    input(pc, sizeof(pc));
    input(cc, sizeof(cc));
    poll(0, 60);
    assert(!fixture.midi_count && controller.view.leds[0][0] == 0x00ff00);
    assert(controller.view.leds[2][0] && controller.view.leds[5][0] == 0xffffff);
    input(wrong_channel, sizeof(wrong_channel));
    input(intermediate, sizeof(intermediate));
    poll(0, 70);
    assert(controller.view.leds[0][0] && controller.view.leds[5][0]);
    input(other_pc, sizeof(other_pc));
    poll(0, 80);
    assert(!fixture.midi_count && !controller.view.leds[0][0] && controller.view.leds[1][0]);
    assert(controller.view.leds[2][0] && controller.view.leds[5][0]);

    set_keys(MC_KEY_A, 90);
    input(off, sizeof(off));
    set_keys(0, 110);
    assert(fixture.midi_count == 1 && fixture.midi[0][1] == 6 && fixture.midi[0][2] == 0);
    set_keys(MC_KEY_A, 130);
    set_keys(0, 150);
    assert(fixture.midi_count == 2 && fixture.midi[1][2] == 127);
    set_keys(MC_KEY_B, 170);
    set_keys(MC_KEY_E, 190);
    poll(MC_KEY_E, 1220);
    assert(!controller.delay_pending && fixture.midi_count == 34);
    for (unsigned channel = 0; channel < 16; ++channel) {
        const unsigned i = 2u + channel * 2u;
        assert(!memcmp(fixture.midi[i], (uint8_t[]){0xb0u | channel, 64, 0}, 3));
        assert(!memcmp(fixture.midi[i + 1u], (uint8_t[]){0xb0u | channel, 123, 0}, 3));
    }
    poll(0, 62000);
    assert(fixture.midi_count == 34);
    set_keys(MC_KEY_1, 62100);
    set_keys(0, 62140);
    assert(controller.view.leds[0][0] && !controller.view.leds[1][0]);
    assert(controller.view.leds[2][0] && controller.view.leds[5][0]);
}

static bool cycle_feedback_page(void *context, unsigned page, McPage *target) {
    (void)context;
    (void)page;
    return load_text(target, "[GlobalSetup]\nledbright=[100]\n"
        "[key1]\nfeedback=[CCSteps][1][27][0][64][127]\nkeytimes=[3]\n"
        "ledcolor1=[0xff0000]\nledcolor2=[0x00ff00]\nledcolor3=[0x0000ff]\n"
        "short_up1=[1][PC][1][-]\nshort_up2=[1][PC][2][-]\nshort_up3=[1][PC][3][-]\n"
        "[key2]\nkeytimes=[3]\nfeedback=[PCSteps][2][1][-][3]\nledcolor3=[0xffffff]\n");
}

static void test_cycle_feedback(void) {
    memset(&fixture, 0, sizeof(fixture));
    const McPlatform platform = {.context = &fixture, .load_page = cycle_feedback_page, .midi = midi};
    mc_controller_init(&controller, platform, 0, 0, 0);
    const uint8_t low[] = {0xb0, 27, 0}, middle[] = {0xb0, 27, 64}, high[] = {0xb0, 27, 127};
    input(middle, sizeof(middle));
    input((uint8_t[]){0xc1, 3}, 2);
    input((uint8_t[]){0xc1, 2}, 2); /* Unmapped value leaves the LED and next action alone. */
    poll(0, 10);
    assert(!fixture.midi_count && controller.view.leds[0][0] == 0x00ff00);
    assert(controller.view.leds[1][0] == 0xffffff && controller.keys[1].step == 0);
    set_keys(MC_KEY_1, 20);
    input(low, sizeof(low)); /* A press already in flight retains its original release action. */
    set_keys(0, 40);
    assert(fixture.midi_count == 1 && fixture.midi[0][1] == 3);
    assert(controller.view.leds[0][0] == 0xff0000);
    set_keys(MC_KEY_1, 60);
    set_keys(0, 80);
    assert(fixture.midi_count == 2 && fixture.midi[1][1] == 2);
    input(high, sizeof(high));
    set_keys(MC_KEY_1, 100);
    set_keys(0, 120);
    assert(fixture.midi_count == 3 && fixture.midi[2][1] == 1);
    assert(!load_text(&controller.pages[1], "[key1]\nfeedback=[PCSteps][1][9][9]\nkeytimes=[2]\n"));
    assert(!load_text(&controller.pages[1], "[key1]\nfeedback=[PCSteps][1][9][8]\nkeytimes=[1]\n"));
}

static void test_track_clock_loop(void) {
    const uint8_t play[] = {0xbf, 16, 127}, stop[] = {0xbf, 17, 127};
    for (unsigned mode = MC_TRACK_LOOP_1_BAR; mode <= MC_TRACK_LOOP_4_BARS; ++mode) {
        const unsigned pulses = MC_CLOCK_TICKS_PER_BAR << (mode - MC_TRACK_LOOP_1_BAR);
        uint32_t at = 0;
        start(0, 0);
        controller.platform.load_track = load_loop_track;
        mc_controller_set_settings(&controller, (McSettings){.clock_mode = MC_CLOCK_FOLLOW_USB,
            .track_start = (McTrackStart)mode});
        loop_clock_pulse(&at, 20833);
        input(play, sizeof(play));
        assert(controller.view.track_state == MC_TRACK_QUEUED);
        for (unsigned i = 1; i < MC_CLOCK_TICKS_PER_BAR; ++i) loop_clock_pulse(&at, 20833);
        assert(!fixture.midi_count);
        loop_clock_pulse(&at, 20833);
        assert(controller.view.track_state == MC_TRACK_PLAYING && fixture.midi_count == 1);
        assert(fixture.midi[0][0] == 0x90 && fixture.midi[0][1] == 60);

        /* Faster host clock mid-phrase. Events follow the pulse position. */
        for (unsigned i = 1; i < pulses / 4; ++i) loop_clock_pulse(&at, i < 12 ? 20833 : 10000);
        assert(fixture.midi_count == 1);
        loop_clock_pulse(&at, 10000);
        assert(fixture.midi_count == 2 && fixture.midi[1][2] == 99);
        for (unsigned i = pulses / 4 + 1; i < pulses; ++i) loop_clock_pulse(&at, 10000);
        assert(fixture.midi_count == 2);
        loop_clock_pulse(&at, 10000);
        assert(fixture.midi_count == 4 && fixture.midi[2][0] == 0x80 && fixture.midi[3][0] == 0x90);

        mc_controller_midi(&controller, MC_USB, 0xfc);
        assert(controller.view.track_state == MC_TRACK_QUEUED && fixture.midi_count == 5);
        assert(fixture.midi[4][0] == 0x80);
        for (unsigned i = 0; i < MC_CLOCK_TICKS_PER_BAR; ++i) loop_clock_pulse(&at, 10000);
        assert(fixture.midi_count == 5);
        mc_controller_midi(&controller, MC_USB, 0xfb);
        for (unsigned i = 1; i < MC_CLOCK_TICKS_PER_BAR; ++i) loop_clock_pulse(&at, 10000);
        assert(fixture.midi_count == 5);
        loop_clock_pulse(&at, 10000);
        assert(fixture.midi_count == 6 && fixture.midi[5][0] == 0x90);

        at += 500000u;
        mc_controller_clock_poll(&controller, at);
        poll(0, at / 1000u);
        assert(controller.view.track_state == MC_TRACK_QUEUED && fixture.midi_count == 7);
        assert(fixture.midi[6][0] == 0x80);
        mc_controller_midi(&controller, MC_USB, 0xfa);
        loop_clock_pulse(&at, 10000);
        assert(fixture.midi_count == 8 && fixture.midi[7][0] == 0x90);
        input(stop, sizeof(stop));
        assert(!controller.view.track_loop && controller.view.track_state == MC_TRACK_IDLE);
        assert(fixture.midi_count == 9 && fixture.midi[8][0] == 0x80);
    }
    mc_controller_set_settings(&controller, (McSettings){.track_start = MC_TRACK_LOOP_1_BAR});
    input(play, sizeof(play));
    assert(controller.view.track_state == MC_TRACK_IDLE);
    assert(!strcmp(controller.view.action, "Enable MIDI Clock"));
}

static bool expression_page(void *context, unsigned page, McPage *target) {
    (void)context;
    (void)page;
    return load_text(target,
        "[GlobalSetup]\nexp1_pickup=[on]\nexp1_curve=[slow]\n"
        "exp1_heel=[1][CC][43][0]\nexp1_toe=[1][CC][43][127]\n"
        "exp2_pickup=[on]\nexp2_min=[127]\nexp2_max=[0]\n");
}

static void test_expression_pickup_and_endpoints(void) {
    memset(&fixture, 0, sizeof(fixture));
    const McPlatform platform = {.context = &fixture, .load_page = expression_page, .midi = midi};
    mc_controller_init(&controller, platform, 0, 0, 0);
    const uint8_t cc[] = {0xb0, 1, 30};
    input(cc, sizeof(cc));
    mc_controller_expression(&controller, 0, 0);
    mc_controller_expression(&controller, 0, 55);
    assert(controller.view.expression_cue == MC_EXP_TOE && fixture.midi_count == 0);
    mc_controller_expression(&controller, 0, 64);
    assert(controller.view.expression_cue == MC_EXP_MIDDLE);
    assert(fixture.midi_count == 1 && fixture.midi[0][2] == 32);
    mc_controller_expression(&controller, 0, 126);
    poll(0, 10);
    assert(fixture.midi_count == 3 && fixture.midi[2][1] == 43 && fixture.midi[2][2] == 127);
    mc_controller_expression(&controller, 0, 123);
    mc_controller_expression(&controller, 0, 126);
    poll(0, 11);
    assert(fixture.midi_count == 5); /* Only the two CC1 changes. */
    mc_controller_expression(&controller, 0, 0);
    poll(0, 12);
    assert(fixture.midi_count == 7 && fixture.midi[6][1] == 43 && fixture.midi[6][2] == 0);

    const uint8_t reverse[] = {0xb0, 7, 40};
    input(reverse, sizeof(reverse));
    mc_controller_expression(&controller, 1, 127);
    assert(controller.view.expression_cue == MC_EXP_HEEL && fixture.midi_count == 7);
    mc_controller_expression(&controller, 1, 80);
    assert(fixture.midi_count == 8 && fixture.midi[7][2] == 47);
    mc_controller_expression_lost(&controller, 1);
    mc_controller_expression(&controller, 1, 127);
    assert(controller.view.expression_cue == MC_EXP_HEEL && fixture.midi_count == 8);
}

static bool host_text_page(void *context, unsigned page, McPage *target) {
    (void)context;
    (void)page;
    return load_text(target, "[GlobalSetup]\ndisplay_text_ch=[1]\nexternalmidicontrol=[on]\n"
        "externalmidicontrolch=[1]\n[keyA]\nshort_dw1=[preset][1]\n");
}

static void test_host_display_text(void) {
    const McPlatform platform = {.load_page = host_text_page, .has_page = page_exists};
    mc_controller_init(&controller, platform, 0, 0, 0);
    const uint8_t begin[] = {0xb0, 99, 79, 0xb0, 98, 67, 0xb0, 6, 2};
    input(begin, sizeof(begin));
    const uint8_t scene[] = {0xb0, 6, 'A', 0xb0, 6, '1'};
    input(scene, sizeof(scene));
    assert(!controller.view.host_text[0]);
    const uint8_t commit[] = {0xb0, 6, 1};
    for (unsigned i = 0; i < sizeof(commit); ++i) mc_controller_midi(&controller, MC_DIN, commit[i]);
    assert(!controller.view.host_text[0]);
    input(commit, sizeof(commit));
    assert(!strcmp(controller.view.host_text, "A1"));
    input(begin, sizeof(begin));
    input(commit, sizeof(commit));
    assert(!controller.view.host_text[0]);
    input(begin, sizeof(begin));
    input(scene, sizeof(scene));
    input(commit, sizeof(commit));
    set_keys(MC_KEY_A, 10);
    assert(controller.view.page_index == 1 && !controller.view.host_text[0]);
}

/* NOR flash: programming clears bits, erasing sets the whole sector. */
static void program_record(uint8_t log[MC_STATE_LOG_SIZE], unsigned *erases, uint8_t page) {
    unsigned at = mc_state_log_free(log);
    if (at >= MC_STATE_LOG_SIZE) {
        memset(log, 0xff, MC_STATE_LOG_SIZE);
        ++*erases;
        at = 0;
    }
    uint8_t record[MC_STATE_RECORD];
    mc_state_log_record(record, page);
    for (unsigned i = 0; i < MC_STATE_RECORD; ++i) log[at + i] &= record[i];
}

static void test_state_log(void) {
    static uint8_t log[MC_STATE_LOG_SIZE];
    memset(log, 0xff, sizeof(log));
    unsigned erases = 0;
    assert(mc_state_log_last(log) == -1 && mc_state_log_free(log) == 0);
    for (unsigned i = 0; i < 2500; ++i) program_record(log, &erases, (uint8_t)(i % 100));
    assert(erases == 2 && mc_state_log_last(log) == 2499 % 100);
    /* A torn record keeps the previous page and the next write skips it. */
    const unsigned torn = mc_state_log_free(log);
    log[torn] = 0x5a;
    log[torn + 1] = 0x07;
    assert(mc_state_log_last(log) == 99 && mc_state_log_free(log) == torn + MC_STATE_RECORD);
    program_record(log, &erases, 42);
    assert(mc_state_log_last(log) == 42);
}

static void test_charge_control(void) {
    McCharge charge = {0};
    assert(!mc_charge_update(&charge, false, 5000, 2500, 1000));
    assert(!mc_charge_update(&charge, true, 3999, 2500, 1000));
    assert(!mc_charge_update(&charge, true, 4000, 2800, 1000));
    assert(!mc_charge_update(&charge, true, 4000, 2599, 1000)); /* Drop of 201 mV. */
    assert(mc_charge_update(&charge, true, 4000, 2599, 1000));
    assert(mc_charge_update(&charge, true, 4000, 3050, 1000));
    assert(!mc_charge_update(&charge, true, 4000, 3051, 1000));
    assert(!mc_charge_update(&charge, true, 4000, 2800, 1000));
    assert(mc_charge_update(&charge, true, 4000, 2799, 1000));
    assert(!mc_charge_update(&charge, true, 3999, 2700, 1000));
    assert(mc_charge_update(&charge, true, 4000, 2500, 1000)); /* Drop of 200 mV. */
    assert(!mc_charge_update(&charge, false, 5000, 2500, 1000));
    assert(mc_charge_update(&charge, true, 5000, 2500, 1000));
    assert(!mc_charge_update(&charge, true, 5000, 1899, 1000));
    assert(mc_charge_update(&charge, true, 5000, 1900, 1000));
}

static void test_led_timing(void) {
    McLedTiming timing = {0};
    assert(mc_led_ready(&timing, 0));
    const uint32_t start = UINT32_MAX - 500u;
    mc_led_sent(&timing, start, 30);
    assert(!mc_led_ready(&timing, start + 900u) && !mc_led_ready(&timing, start + 1199u));
    assert(mc_led_ready(&timing, start + 1200u) && mc_led_ready(&timing, start + 0x90000000u));
}

static void test_charge_limits_survive_pause(void) {
    enum { MINUTE = 60000 };
    McCharge charge = {0};
    uint32_t now = 1000;
    assert(mc_charge_update(&charge, true, 5000, 2500, now));
    for (unsigned i = 0; i < 200; ++i) assert(mc_charge_update(&charge, true, 5000, 2500, now += MINUTE));
    mc_charge_pause(&charge);
    assert(!charge.enabled);
    now += 60u * MINUTE;
    assert(mc_charge_update(&charge, true, 5000, 2500, now));
    for (unsigned i = 0; i < 39; ++i) assert(mc_charge_update(&charge, true, 5000, 2500, now += MINUTE));
    assert(!mc_charge_update(&charge, true, 5000, 2500, now += MINUTE));
    mc_charge_pause(&charge);
    assert(!mc_charge_update(&charge, true, 5000, 2500, now += MINUTE));
    assert(!mc_charge_update(&charge, true, 0, 2500, now += MINUTE));
    assert(mc_charge_update(&charge, true, 5000, 2500, now += MINUTE));
}

static void test_power_display_updates(void) {
    static McPage page;
    mc_page_defaults(&page);
    controller.view = (McView){.page = &page};
    controller.dirty = false;
    mc_controller_power(&controller, 0, 2400, false);
    assert(!controller.dirty && controller.view.battery_mv == 2400);

    mc_controller_power(&controller, 5000, 2400, true);
    assert(controller.dirty && controller.view.charging);
    controller.dirty = false;
    mc_controller_power(&controller, 5000, 2500, true);
    assert(controller.dirty && controller.view.charging);
    controller.dirty = false;
    mc_controller_power(&controller, 5000, 2500, false);
    assert(controller.dirty && !controller.view.charging);

    page.debug_power = true;
    controller.dirty = false;
    mc_controller_power(&controller, 4900, 2500, false);
    assert(controller.dirty && controller.view.supply_mv == 4900);
    controller.dirty = false;
    mc_controller_power(&controller, 4900, 2500, false);
    assert(!controller.dirty);
}

int main(void) {
    test_charge_control();
    test_charge_limits_survive_pause();
    test_led_timing();
    test_state_log();
    test_power_display_updates();
    test_gestures();
    test_long_press_without_long_actions();
    test_scene_ignores_hold();
    test_state_follows_incoming_midi();
    test_led_animation();
    test_momentary_light();
    test_host_controlled_light();
    test_gesture_leds();
    test_scene_resets_stomps();
    test_feedback_sources();
    test_page_select_cc();
    test_bank_preselect();
    test_double_press();
    test_cc_ramp();
    test_din_thru();
    test_long_sysex_thru();
    test_midi_log();
    test_live_reports();
    test_identity();
    test_remote_and_page();
    test_values_and_track();
    test_empty_take();
    test_midi_framing();
    test_usb_packets();
    test_kemper();
    test_player_preset();
    test_bank_edges_keep_slot();
    test_kemper_channel();
    test_kemper_rig_changed_on_player();
    test_parser_strictness();
    test_track_full();
    test_track_pool();
    test_hid_number_row();
    test_display_settings();
    test_page_picker();
    test_compact_menu();
    test_menu_scroll_window();
    test_segment_menu();
    test_runtime_calibration_and_midi_feedback();
    test_usb_setup_menu();
    test_expression_calibration();
    test_expression_presence();
    test_boot_fallback_expression_and_tempo();
    test_remote_tempo();
    test_midi_routes();
    test_wireless_menu_and_routes();
    test_jack_menu_and_encoder_only();
    test_board_back_key();
    test_midi_queue_overload();
    test_midi_diagnostics();
    test_clock_timing();
    test_clock_pulse_width();
    test_global_clock();
    test_wireless_clock();
    test_track_clock_start();
    test_track_clock_loop();
    test_fixed_loop_recording();
    test_deferred_track_save();
    test_scene_feedback_and_panic();
    test_cycle_feedback();
    test_expression_pickup_and_endpoints();
    test_host_display_text();
    puts("Controller checks passed");
    return 0;
}
