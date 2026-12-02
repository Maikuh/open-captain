#include "hardware.h"
#include "pixels.pio.h"

#include "hardware/adc.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"
#include "hardware/uart.h"
#include "pico/stdlib.h"

#include <string.h>

enum { MIDI_TX = 16, MIDI_RX = 17, PIXELS = 7, ENCODER_PUSH = 0, ENCODER_A = 2, ENCODER_B = 3 };
enum { MIDI_ROUTE = 4, RADIO_MODE = 5, CHARGER_ENABLE = 6, SUPPLY_ADC = 26, BATTERY_ADC = 29 };
enum { MIDI_BAUD = 31250, RADIO_CONFIG_BAUD = 9600 };
#if CAPTAIN_ENABLE_RADIO
typedef enum { WIRED, RADIO_SETTLE, RADIO_SEND, RADIO_RESTART, RADIO_READY } RadioState;
static RadioState radio;
static uint32_t radio_at;
static uint8_t radio_id, radio_db;
#endif
static const uint8_t footswitch[] = {1, 25, 24, 23, 20, 9, 10, 11, 18, 19};
static const uint8_t expression_pins[MC_EXPRESSION_INPUTS] = {27, 28};
static uint8_t tx_data[512];
static unsigned tx_read, tx_write;
static unsigned pixel_sm;
static uint32_t pixels[MC_KEYS][3];
static uint32_t last_battery, encoder_changed;
static unsigned encoder_state;
static int encoder_accumulator;
static bool encoder_raw, encoder_stable;
static McExpressionCalibration expression_calibration[MC_EXPRESSION_INPUTS];
static McExpressionFilter expression_filter[MC_EXPRESSION_INPUTS];
static McExpressionPresence expression_presence[MC_EXPRESSION_INPUTS];
static uint16_t expression_down[MC_EXPRESSION_INPUTS];
static uint32_t expression_phase_at;
static enum { EXP_START, EXP_PULL_DOWN, EXP_PULL_UP, EXP_SETTLE } expression_phase;

static void output(unsigned pin, bool level) {
    gpio_init(pin);
    gpio_put(pin, level);
    gpio_set_dir(pin, GPIO_OUT);
}

static void input(unsigned pin) {
    gpio_init(pin);
    gpio_pull_up(pin);
}

static unsigned encoder_position(void) {
    return (unsigned)gpio_get(ENCODER_A) << 1 | (unsigned)gpio_get(ENCODER_B);
}

void mc_board_init(void) {
    for (unsigned i = 0; i < MC_KEYS; ++i) input(footswitch[i]);
    input(ENCODER_PUSH);
    input(ENCODER_A);
    input(ENCODER_B);
    output(MIDI_ROUTE, true);
    output(RADIO_MODE, true);
    output(CHARGER_ENABLE, false);
    uart_init(uart0, MIDI_BAUD);
    gpio_set_function(MIDI_TX, GPIO_FUNC_UART);
    gpio_set_function(MIDI_RX, GPIO_FUNC_UART);
    gpio_pull_up(MIDI_RX);
    adc_init();
    adc_gpio_init(SUPPLY_ADC);
    adc_gpio_init(BATTERY_ADC);
    for (unsigned i = 0; i < MC_EXPRESSION_INPUTS; ++i) adc_gpio_init(expression_pins[i]);

    pixel_sm = pio_claim_unused_sm(pio0, true);
    const unsigned offset = pio_add_program(pio0, &captain_pixels_program);
    pio_sm_config config = captain_pixels_program_get_default_config(offset);
    sm_config_set_sideset_pins(&config, PIXELS);
    sm_config_set_out_shift(&config, false, true, 24);
    sm_config_set_fifo_join(&config, PIO_FIFO_JOIN_TX);
    sm_config_set_clkdiv(&config, (float)clock_get_hz(clk_sys) / 8000000.0f);
    pio_gpio_init(pio0, PIXELS);
    pio_sm_set_consecutive_pindirs(pio0, pixel_sm, PIXELS, 1, true);
    pio_sm_init(pio0, pixel_sm, offset, &config);
    pio_sm_set_enabled(pio0, pixel_sm, true);
    for (unsigned i = 0; i < MC_KEYS * 3; ++i) pio_sm_put_blocking(pio0, pixel_sm, 0);
}

uint16_t mc_board_keys(void) {
    uint16_t keys = 0;
    for (unsigned i = 0; i < MC_KEYS; ++i) {
        if (!gpio_get(footswitch[i])) keys |= (uint16_t)(1u << i);
    }
    return keys;
}

bool mc_board_encoder_pressed(void) { return !gpio_get(ENCODER_PUSH); }

uint16_t mc_board_expression_raw(unsigned input) {
    adc_select_input(expression_pins[input] - 26u);
    return adc_read();
}

void mc_board_prepare_play(const McExpressionCalibration calibration[MC_EXPRESSION_INPUTS]) {
    encoder_state = encoder_position();
    encoder_accumulator = 0;
    encoder_raw = encoder_stable = mc_board_encoder_pressed();
    memcpy(expression_calibration, calibration, sizeof(expression_calibration));
    memset(expression_filter, 0, sizeof(expression_filter));
    memset(expression_presence, 0, sizeof(expression_presence));
    expression_phase = EXP_START;
    for (unsigned i = 0; i < MC_EXPRESSION_INPUTS; ++i) gpio_disable_pulls(expression_pins[i]);
}

void mc_board_midi(const uint8_t *data, unsigned length) {
    const unsigned room = (tx_read + sizeof(tx_data) - tx_write - 1u) % sizeof(tx_data);
    if (length > room) return;
    for (unsigned i = 0; i < length; ++i) {
        tx_data[tx_write] = data[i];
        tx_write = (tx_write + 1u) % sizeof(tx_data);
    }
}

#if CAPTAIN_ENABLE_RADIO
/* Gold uses the same UART for the selected wired or radio path. */
static void radio_task(const McPage *page, uint32_t now) {
    if (!page->wireless) {
        if (radio != WIRED) {
            if ((uart_get_hw(uart0)->fr & UART_UARTFR_BUSY_BITS)) return;
            gpio_put(RADIO_MODE, true);
            gpio_put(MIDI_ROUTE, true);
            uart_set_baudrate(uart0, MIDI_BAUD);
            radio = WIRED;
        }
        return;
    }
    switch (radio) {
        case WIRED:
        case RADIO_READY:
            if (radio == RADIO_READY && radio_id == page->wireless_id && radio_db == page->wireless_db) break;
            if ((uart_get_hw(uart0)->fr & UART_UARTFR_BUSY_BITS)) break;
            radio_id = page->wireless_id;
            radio_db = page->wireless_db;
            uart_set_baudrate(uart0, RADIO_CONFIG_BAUD);
            gpio_put(RADIO_MODE, false);
            gpio_put(MIDI_ROUTE, false);
            radio_at = now;
            radio = RADIO_SETTLE;
            break;
        case RADIO_SETTLE:
            if (now - radio_at >= 30) {
                /* Module setup: address byte, RF power byte, additive checksum. */
                uint8_t frame[18] = {0xaa, 0x5a, radio_id, 0x44, 0x11, 0x33, 0, radio_db,
                                     0, 5, 0, 100, 0, 0, 0, 18, 0, 0};
                for (unsigned i = 0; i < 17; ++i) frame[17] += frame[i];
                for (unsigned i = 0; i < sizeof(frame); ++i) uart_putc_raw(uart0, (char)frame[i]);
                radio_at = now;
                radio = RADIO_SEND;
            }
            break;
        case RADIO_SEND:
            if (now - radio_at >= 100) {
                while (uart_is_readable(uart0)) (void)uart_getc(uart0);
                gpio_put(RADIO_MODE, true);
                uart_set_baudrate(uart0, MIDI_BAUD);
                radio_at = now;
                radio = RADIO_RESTART;
            }
            break;
        case RADIO_RESTART:
            if (now - radio_at >= 5) radio = RADIO_READY;
            break;
    }
}

#endif

static unsigned read_voltage(unsigned gpio) {
    adc_select_input(gpio - 26u);
    return ((unsigned)adc_read() * 9900u + 2048u) / 4096u;
}

static void poll_encoder(McController *mc, uint32_t now) {
    static const int8_t transition[] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
    const unsigned position = encoder_position();
    if ((encoder_state ^ position) == 3) encoder_accumulator = 0;
    else encoder_accumulator += transition[encoder_state * 4u + position];
    encoder_state = position;
    const int step = encoder_accumulator / 4;
    encoder_accumulator %= 4;
    const bool raw = mc_board_encoder_pressed();
    if (raw != encoder_raw) {
        encoder_raw = raw;
        encoder_changed = now;
    }
    if (now - encoder_changed >= 15) encoder_stable = encoder_raw;
    mc_controller_encoder(mc, step, encoder_stable);
}

static void poll_expression(McController *mc, uint32_t now) {
    /* Only sample for expression with both pulls off and the input settled. */
    enum { PULL_SETTLE_MS = 4, UNBIASED_SETTLE_MS = 3 };
    const unsigned delay = expression_phase == EXP_SETTLE ? UNBIASED_SETTLE_MS : PULL_SETTLE_MS;
    if (expression_phase != EXP_START && now - expression_phase_at < delay) return;
    expression_phase_at = now;
    switch (expression_phase) {
        case EXP_START:
            for (unsigned i = 0; i < MC_EXPRESSION_INPUTS; ++i) gpio_pull_down(expression_pins[i]);
            expression_phase = EXP_PULL_DOWN;
            break;
        case EXP_PULL_DOWN:
            for (unsigned i = 0; i < MC_EXPRESSION_INPUTS; ++i) {
                expression_down[i] = mc_board_expression_raw(i);
                gpio_pull_up(expression_pins[i]);
            }
            expression_phase = EXP_PULL_UP;
            break;
        case EXP_PULL_UP:
            for (unsigned i = 0; i < MC_EXPRESSION_INPUTS; ++i) {
                const bool was_present = expression_presence[i].present;
                const uint16_t up = mc_board_expression_raw(i);
                gpio_disable_pulls(expression_pins[i]);
                if (!mc_expression_presence(&expression_presence[i], expression_down[i], up) && was_present) {
                    expression_filter[i] = (McExpressionFilter){0};
                    mc_controller_expression_lost(mc, i);
                }
            }
            expression_phase = EXP_SETTLE;
            break;
        case EXP_SETTLE:
            for (unsigned i = 0; i < MC_EXPRESSION_INPUTS; ++i) {
                unsigned value;
                if (expression_presence[i].present &&
                    mc_expression_sample(&expression_filter[i], expression_calibration[i],
                                         mc_board_expression_raw(i), &value)) {
                    mc_controller_expression(mc, i, value);
                }
            }
            expression_phase = EXP_START;
            break;
    }
}

void mc_board_poll(McController *mc, uint32_t now) {
#if CAPTAIN_ENABLE_RADIO
    radio_task(mc->view.page, now);
    const bool radio_enabled = mc->view.page->wireless;
    const bool ready = radio_enabled ? radio == RADIO_READY : radio == WIRED;
#else
    const bool radio_enabled = false, ready = true;
#endif
    if (ready) {
        const McPort port = radio_enabled ? MC_RADIO : MC_DIN;
        unsigned budget = 64;
        while (uart_is_readable(uart0) && budget--) mc_controller_midi(mc, port, (uint8_t)uart_getc(uart0));
        while (tx_read != tx_write && uart_is_writable(uart0)) {
            uart_get_hw(uart0)->dr = tx_data[tx_read];
            tx_read = (tx_read + 1u) % sizeof(tx_data);
        }
    }
    poll_encoder(mc, now);
    poll_expression(mc, now);
    if (now - last_battery >= 1000) {
        last_battery = now;
        const unsigned battery = read_voltage(BATTERY_ADC);
        mc_controller_battery(mc, battery >= 1900 && battery <= 3500 ? (battery + 25u) / 50u * 50u : 0);
#if CAPTAIN_ENABLE_CHARGE
        const unsigned supply = read_voltage(SUPPLY_ADC);
        const unsigned cutoff = gpio_get(CHARGER_ENABLE) ? 3050u : 2800u;
        gpio_put(CHARGER_ENABLE, mc->view.page->battery_charge && supply > 4000 && battery >= 1900 && battery < cutoff);
#endif
    }
}

void mc_board_show(void *context, const McView *view) {
    (void)context;
    if (memcmp(pixels, view->leds, sizeof(pixels))) {
        memcpy(pixels, view->leds, sizeof(pixels));
        for (unsigned key = 0; key < MC_KEYS; ++key) {
            for (unsigned led = 0; led < 3; ++led) {
                const unsigned physical = key >= 5 && led ? 3u - led : led;
                const uint32_t rgb = pixels[key][physical], grb = ((rgb & 0x00ff00u) << 8)
                                    | ((rgb & 0xff0000u) >> 8) | (rgb & 0xffu);
                pio_sm_put_blocking(pio0, pixel_sm, grb << 8);
            }
        }
    }
    mc_display_view(view);
}
