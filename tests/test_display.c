/* Compiled in so a test can drop the strip cache and force a full redraw. */
#include "display.c"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>

static uint32_t now;
static uint8_t last_command, window[2][4], panel[HEIGHT][WIDTH * 2], reference[HEIGHT][WIDTH * 2];
static bool data_mode, strip_pending;
static unsigned strips, backlight;
static spi_hw_t spi_registers;
static bool has_background;
static McPage page;
static McView view;

spi_inst_t *const spi1 = NULL;
absolute_time_t get_absolute_time(void) { return now++; }
uint32_t to_ms_since_boot(absolute_time_t time) { return (uint32_t)time; }
void sleep_ms(uint32_t ms) { now += ms; }
void gpio_init(unsigned pin) { (void)pin; }
void gpio_set_dir(unsigned pin, bool out) { (void)pin; (void)out; }
void gpio_set_function(unsigned pin, enum gpio_function function) { (void)pin; (void)function; }
void gpio_put(unsigned pin, bool value) { if (pin == TFT_DC) data_mode = value; }
unsigned pwm_gpio_to_slice_num(unsigned pin) { return pin / 2u; }
void pwm_set_wrap(unsigned slice, uint16_t wrap) { (void)slice; (void)wrap; }
void pwm_set_enabled(unsigned slice, bool enabled) { (void)slice; (void)enabled; }
void pwm_set_gpio_level(unsigned pin, uint16_t level) { assert(pin == TFT_PWM); backlight = level; }
unsigned spi_init(spi_inst_t *spi, unsigned baud) { (void)spi; return baud; }
bool spi_is_busy(const spi_inst_t *spi) { (void)spi; return false; }
bool spi_is_readable(const spi_inst_t *spi) { (void)spi; return false; }
spi_hw_t *spi_get_hw(spi_inst_t *spi) { (void)spi; return &spi_registers; }
unsigned spi_get_dreq(spi_inst_t *spi, bool transmit) { (void)spi; (void)transmit; return 0; }
int spi_write_blocking(spi_inst_t *spi, const uint8_t *data, size_t length) {
    (void)spi;
    assert(!strip_pending);
    if (!data_mode) last_command = *data;
    else if (last_command == 0x2a || last_command == 0x2b) {
        assert(length == 4);
        memcpy(window[last_command - 0x2a], data, length);
    }
    return (int)length;
}
int dma_claim_unused_channel(bool required) { return required ? 0 : -1; }
dma_channel_config dma_channel_get_default_config(unsigned channel) { return (dma_channel_config){channel}; }
void channel_config_set_transfer_data_size(dma_channel_config *config, enum dma_channel_transfer_size size) {
    config->size = size;
}
void channel_config_set_dreq(dma_channel_config *config, unsigned dreq) { (void)config; (void)dreq; }
void dma_channel_configure(unsigned channel, const dma_channel_config *config, volatile void *write,
                           const volatile void *read, uint32_t count, bool trigger) {
    (void)channel; (void)config; (void)write; (void)read; (void)count;
    assert(!trigger);
}
void dma_channel_transfer_from_buffer_now(unsigned channel, const volatile void *read, uint32_t count) {
    (void)channel;
    const unsigned first = (window[1][0] << 8 | window[1][1]) - ROW_OFFSET;
    const unsigned last = (window[1][2] << 8 | window[1][3]) - ROW_OFFSET;
    assert(last_command == 0x2c && last < HEIGHT && (last - first + 1u) * WIDTH * 2u == count);
    memcpy(panel[first], (const void *)read, count);
    ++strips;
    strip_pending = true;
}
void dma_channel_wait_for_finish_blocking(unsigned channel) { (void)channel; strip_pending = false; }
bool dma_channel_is_busy(unsigned channel) { (void)channel; return false; }

bool mc_background_available(void) { return has_background; }
bool mc_background_row(unsigned y, uint16_t colors[MC_BACKGROUND_SIZE]) {
    for (unsigned x = 0; x < MC_BACKGROUND_SIZE; ++x) colors[x] = (uint16_t)(0x4000u | y << 6 | x >> 2);
    return true;
}

static unsigned draw(void) {
    strips = 0;
    mc_display_view(&view);
    for (unsigned i = 0; i < 2u * HEIGHT / ROWS + 2u; ++i) mc_display_poll();
    return strips;
}

/* The cached update must leave the same picture as drawing every strip. */
static unsigned draw_checked(void) {
    const unsigned sent = draw();
    memcpy(reference, panel, sizeof(panel));
    memset(panel, 0xa5, sizeof(panel));
    for (unsigned i = 0; i < HEIGHT / ROWS; ++i) strip_hash[i] = ~strip_hash[i];
    current_row = 0;
    for (unsigned i = 0; i < HEIGHT / ROWS + 2u; ++i) mc_display_poll();
    assert(!memcmp(reference, panel, sizeof(panel)));
    return sent;
}

static unsigned pixels_of(uint16_t color) {
    unsigned count = 0;
    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned x = 0; x < WIDTH; ++x)
            count += panel[y][x * 2] == color >> 8 && panel[y][x * 2 + 1] == (color & 255u);
    return count;
}

int main(void) {
    const Palette *classic = &palettes[MC_THEME_CLASSIC];
    mc_display_init();
    assert(!backlight);
    mc_display_splash();
    assert(backlight == backlight_target && pixels_of(classic->accent) && pixels_of(classic->background));

    mc_page_defaults(&page);
    snprintf(page.name, sizeof(page.name), "Verse");
    view = (McView){.page = &page};
    snprintf(view.action, sizeof(view.action), "Clean");
    draw_checked();
    assert(!draw());

    view.held_keys = MC_KEY_1;
    const unsigned held = draw_checked();
    assert(held && held <= 2);
    assert(pixels_of(classic->accent));

    page.display_theme = MC_THEME_AMBER;
    assert(draw_checked() == HEIGHT / ROWS);
    assert(!pixels_of(classic->background) && pixels_of(palettes[MC_THEME_AMBER].background));

    has_background = true;
    assert(draw_checked() == HEIGHT / ROWS);
    assert(pixels_of(0x4000u | 239u << 6) == 4 && pixels_of(palettes[MC_THEME_AMBER].accent));
    assert(!pixels_of(palettes[MC_THEME_AMBER].background));
    has_background = false;

    /* Widest text and values, to let the sanitizers check the drawing bounds. */
    memset(page.name, 'W', sizeof(page.name) - 1);
    memset(view.action, 'W', sizeof(view.action) - 1);
    snprintf(view.midi_feedback, sizeof(view.midi_feedback), "\xc3\x89\xff\xe2\x82");
    view.held_keys = 0x3ff;
    view.expression_input = 2;
    view.expression_value = 100;
    view.expression_cue = MC_EXP_HEEL;
    view.battery_mv = UINT16_MAX;
    view.charging = page.display_battery = page.display_expression = page.debug_power = true;
    view.page_error = true;
    view.page_error_slot = 99;
    view.page_error_line = UINT16_MAX;
    draw_checked();
    view.has_program = true;
    view.program = 16383;
    page.display_group = 10;
    draw_checked();
    page.display_midi_log = true;
    for (unsigned i = 0; i < MC_MIDI_LOG; ++i)
        mc_midi_log_line(&view.midi_log[i], i & 1, (const uint8_t[]){0xbf, 127, 127}, 3);
    draw_checked();
    assert(!strcmp(view.midi_log[1].text, "<CC127 127 / Ch 16"));
    bool shown = false;
    for (unsigned i = 0; i < requested.count; ++i) shown |= !strcmp(requested.lines[i].text, view.midi_log[4].text);
    assert(shown);
    page.display_midi_log = false;
    view.menu_open = true;
    for (unsigned item = 0; item < MC_MENU_COUNT; ++item) {
        view.menu_item = (McMenuItem)item;
        draw_checked();
    }
    view.menu_open = false;
    view.tuner_active = true;
    for (int cents = -50; cents <= 50; cents += 50) {
        view.cents = cents;
        draw_checked();
    }
    puts("Display checks passed");
    return 0;
}
