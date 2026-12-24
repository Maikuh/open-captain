#include "hardware.h"
#include "pixels.pio.h"

#include "captain/charge.h"
#include "captain/led_timing.h"
#include "hardware/adc.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"
#include "hardware/uart.h"
#include "pico/stdlib.h"

#include <string.h>

#if MC_BOARD_JACKS
/* Stock EXP/SW firmware counts steps on GP3 edges. The turning direction is unverified. */
enum { MIDI_TX = 16, MIDI_RX = 17, PIXELS = 7, ENCODER_PUSH = 4, ENCODER_A = 3, ENCODER_B = 2 };
enum { PIXEL_COUNT = 3 };
#else
enum { MIDI_TX = 16, MIDI_RX = 17, PIXELS = 7, ENCODER_PUSH = 0, ENCODER_A = 2, ENCODER_B = 3 };
enum { MIDI_ROUTE = 4, RADIO_MODE = 5, CHARGER_ENABLE = 6, SUPPLY_ADC = 26, BATTERY_ADC = 29 };
enum { PIXEL_COUNT = MC_BOARD_SWITCH_COUNT * 3 };
#endif
enum { MIDI_BAUD = 31250, RADIO_CONFIG_BAUD = 9600 };
enum { ENCODER_EDGES_PER_DETENT = 2 };
#if CAPTAIN_ENABLE_CHARGE
enum { POWER_POLL_MS = 500 };
static McCharge charge;
#else
enum { POWER_POLL_MS = 1000 };
#endif
#if !CAPTAIN_RAM_TRIAL
typedef enum { WIRED, RADIO_SETTLE, RADIO_SEND, RADIO_RESTART, RADIO_READY } RadioState;
static RadioState radio;
static uint32_t radio_at;
static uint8_t radio_id, radio_db;
static bool queued_wireless;
static uint8_t queued_radio_id, queued_radio_db;
#endif
#if defined(CAPTAIN_BOARD_MINI6)
static const uint8_t footswitch[] = {1, 25, 24, 9, 10, 11};
#elif defined(CAPTAIN_BOARD_NANO4)
static const uint8_t footswitch[] = {1, 25, 9, 10};
#elif defined(CAPTAIN_BOARD_DUO)
static const uint8_t footswitch[] = {11, 9}; /* Bottom KEY0, then top KEY1. */
#elif defined(CAPTAIN_BOARD_ONE)
static const uint8_t footswitch[] = {11};
#elif defined(CAPTAIN_BOARD_LITE8)
static const uint8_t footswitch[] = {1, 25, 24, 23, 9, 10, 11, 18};
enum { DISPLAY_ENABLE = 19 }; /* Stock drives it high before the display starts; its role is unconfirmed. */
#elif !MC_BOARD_JACKS
static const uint8_t footswitch[] = {1, 25, 24, 23, 20, 9, 10, 11, 18, 19};
#endif
#if !MC_BOARD_JACKS
_Static_assert(sizeof(footswitch) == MC_BOARD_SWITCH_COUNT, "Incorrect switch pin count");
#endif
static uint8_t tx_data[512 + 3 * (MC_PANIC_MESSAGES + MC_RELEASE_RESERVE)];
static McMidiQueue midi_tx = {.data = tx_data, .capacity = sizeof(tx_data), .stride = 1};
static uint32_t midi_overruns;
/* DMA copies whole DR words so the FE/PE/BE/OE flags reach the parser, and the 32-byte
   hardware FIFO no longer has to outlast a display redraw or flash erase (~80 ms of input). */
enum { MIDI_RX_RING_BITS = 10, MIDI_RX_RING_WORDS = (1u << MIDI_RX_RING_BITS) / sizeof(uint32_t) };
#define MIDI_RX_TRANSFERS 0xffffffffu
static uint32_t midi_rx_ring[MIDI_RX_RING_WORDS] __attribute__((aligned(1u << MIDI_RX_RING_BITS)));
static unsigned midi_rx_dma;
static uint32_t midi_rx_armed_at, midi_rx_consumed;
static unsigned pixel_sm;
static uint32_t pixels[MC_KEYS][3], wanted_pixels[MC_KEYS][3];
static McLedTiming led_timing;
#if MC_BOARD_SEGMENTED
static uint32_t menu_dip_changed;
static bool menu_dip_raw, menu_dip_stable;
#endif
#if MC_BOARD_POWER
static uint32_t last_battery;
#endif
#if !MC_BOARD_COMPACT
static uint32_t encoder_changed;
static unsigned encoder_state;
static int encoder_accumulator;
static bool encoder_raw, encoder_stable;
#endif

#if MC_BOARD_POWER
static void output(unsigned pin, bool level) {
    gpio_init(pin);
    gpio_put(pin, level);
    gpio_set_dir(pin, GPIO_OUT);
}
#endif

static void input(unsigned pin) {
    gpio_init(pin);
    gpio_pull_up(pin);
}

#if !MC_BOARD_COMPACT
static unsigned encoder_position(void) {
    return (unsigned)gpio_get(ENCODER_A) << 1 | (unsigned)gpio_get(ENCODER_B);
}
#endif

/* Total words written. write_addr gives the ring position. transfer_count adds the laps
   and can run one transfer ahead of write_addr, so it is snapped to that position. */
static uint32_t midi_rx_written(void) {
    const uint32_t counted = midi_rx_armed_at + (MIDI_RX_TRANSFERS - dma_hw->ch[midi_rx_dma].transfer_count);
    const uint32_t index = (dma_hw->ch[midi_rx_dma].write_addr - (uintptr_t)midi_rx_ring) / sizeof(uint32_t);
    const uint32_t ahead = (counted - index) % MIDI_RX_RING_WORDS;
    return ahead < MIDI_RX_RING_WORDS / 2u ? counted - ahead : counted + (MIDI_RX_RING_WORDS - ahead);
}

static void midi_rx_start(void) {
    midi_rx_dma = (unsigned)dma_claim_unused_channel(true);
    dma_channel_config config = dma_channel_get_default_config(midi_rx_dma);
    channel_config_set_transfer_data_size(&config, DMA_SIZE_32);
    channel_config_set_read_increment(&config, false);
    channel_config_set_write_increment(&config, true);
    channel_config_set_ring(&config, true, MIDI_RX_RING_BITS);
    channel_config_set_dreq(&config, uart_get_dreq_num(uart0, false));
    hw_set_bits(&uart_get_hw(uart0)->dmacr, UART_UARTDMACR_RXDMAE_BITS);
    dma_channel_configure(midi_rx_dma, &config, midi_rx_ring, &uart_get_hw(uart0)->dr,
                          dma_encode_transfer_count(MIDI_RX_TRANSFERS), true);
}

/* RP2040 has no endless DMA mode. The count lasts ~16 days at full MIDI rate, and the
   UART FIFO holds input until the channel is re-armed where it stopped. */
static void midi_rx_rearm(void) {
    if (dma_channel_is_busy(midi_rx_dma)) return;
    midi_rx_armed_at += MIDI_RX_TRANSFERS;
    dma_channel_set_trans_count(midi_rx_dma, dma_encode_transfer_count(MIDI_RX_TRANSFERS), true);
}

static void midi_rx_discard(void) {
    midi_rx_consumed = midi_rx_written();
    uart_get_hw(uart0)->rsr = 0;
}

void mc_board_init(void) {
#if !MC_BOARD_JACKS
    for (unsigned i = 0; i < MC_BOARD_SWITCH_COUNT; ++i) input(footswitch[i]);
#endif
#if MC_BOARD_SEGMENTED
    input(MC_BOARD_MENU_DIP);
#endif
#if !MC_BOARD_COMPACT
    input(ENCODER_PUSH);
    input(ENCODER_A);
    input(ENCODER_B);
#endif
#if MC_BOARD_POWER
    output(MIDI_ROUTE, true);
    output(RADIO_MODE, true);
    output(CHARGER_ENABLE, false);
#endif
#if defined(CAPTAIN_BOARD_LITE8)
    output(DISPLAY_ENABLE, true);
    sleep_ms(10);
#endif
    uart_init(uart0, MIDI_BAUD);
    gpio_set_function(MIDI_TX, GPIO_FUNC_UART);
    gpio_set_function(MIDI_RX, GPIO_FUNC_UART);
    gpio_pull_up(MIDI_RX);
    midi_rx_start();
#if !MC_BOARD_COMPACT
    adc_init();
#if MC_BOARD_POWER
    adc_gpio_init(SUPPLY_ADC);
    adc_gpio_init(BATTERY_ADC);
#endif
    mc_expression_inputs_init();
#endif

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
    for (unsigned i = 0; i < PIXEL_COUNT; ++i) pio_sm_put_blocking(pio0, pixel_sm, 0);
    mc_led_sent(&led_timing, time_us_32(), PIXEL_COUNT);
}

#if !MC_BOARD_JACKS
static unsigned switch_slot(unsigned index) {
    if (MC_BOARD_SEGMENTED) return index;
    const unsigned row_size = MC_BOARD_SWITCH_COUNT / 2u;
    return index < row_size ? index : 5u + index - row_size;
}
#endif

uint16_t mc_board_keys(void) {
#if MC_BOARD_JACKS
    return mc_jacks_keys();
#else
    uint16_t keys = 0;
    for (unsigned i = 0; i < MC_BOARD_SWITCH_COUNT; ++i) {
        if (!gpio_get(footswitch[i])) keys |= (uint16_t)(1u << switch_slot(i));
    }
    return keys;
#endif
}

bool mc_board_encoder_pressed(void) {
#if MC_BOARD_COMPACT
    return false;
#else
    return !gpio_get(ENCODER_PUSH);
#endif
}

void mc_board_sync_encoder(void) {
#if !MC_BOARD_COMPACT
    encoder_state = encoder_position();
    encoder_accumulator = 0;
    encoder_raw = encoder_stable = mc_board_encoder_pressed();
#endif
}

void mc_board_prepare_play(const McExpressionCalibration calibration[MC_EXPRESSION_INPUTS]) {
#if MC_BOARD_SEGMENTED
    menu_dip_raw = menu_dip_stable = gpio_get(MC_BOARD_MENU_DIP);
#endif
#if MC_BOARD_COMPACT
    (void)calibration;
#else
    mc_board_sync_encoder();
    mc_expression_inputs_prepare(calibration);
#endif
    midi_rx_discard();
}

static void sync_midi_output(const McView *view) {
#if !CAPTAIN_RAM_TRIAL
    const bool wireless = view->settings.wireless;
    const McPage *page = view->page;
    if (wireless == queued_wireless &&
        (!wireless || (queued_radio_id == page->wireless_id && queued_radio_db == page->wireless_db))) return;
    /* Bytes queued for the previous output or pairing ID belong to that route. */
    mc_midi_queue_clear(&midi_tx);
    queued_wireless = wireless;
    queued_radio_id = page->wireless_id;
    queued_radio_db = page->wireless_db;
#else
    (void)view;
#endif
}

void mc_board_midi(const McView *view, const uint8_t *data, unsigned length) {
    sync_midi_output(view);
#if !CAPTAIN_RAM_TRIAL
    /* During mux changes, skip clock pulses that could only arrive late as a burst. */
    if (length == 1 && data[0] == 0xf8 &&
        (queued_wireless ? radio != RADIO_READY || queued_radio_id != radio_id || queued_radio_db != radio_db :
                           radio != WIRED)) return;
#endif
    mc_midi_queue_send(&midi_tx, data, length, mc_midi_is_release(data, length));
}

void mc_board_midi_panic(const McView *view) {
    sync_midi_output(view);
    mc_midi_queue_panic(&midi_tx);
}

bool mc_board_midi_fits(unsigned bytes) { return mc_midi_queue_fits(&midi_tx, bytes); }
uint32_t mc_board_midi_dropped(void) { return midi_tx.dropped; }
uint32_t mc_board_midi_overruns(void) { return midi_overruns; }

#if !CAPTAIN_RAM_TRIAL
/* The radio and DIN paths share the same UART on Gold and Blue. */
static bool radio_task(const McView *view, uint32_t now) {
    if (!view->settings.wireless) {
        if (radio != WIRED) {
            if ((uart_get_hw(uart0)->fr & UART_UARTFR_BUSY_BITS)) return false;
            gpio_put(RADIO_MODE, true);
            gpio_put(MIDI_ROUTE, true);
            uart_set_baudrate(uart0, MIDI_BAUD);
            midi_rx_discard();
            radio = WIRED;
        }
        return true;
    }
    const McPage *page = view->page;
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
                midi_rx_discard();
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
    return radio == RADIO_READY && radio_id == page->wireless_id && radio_db == page->wireless_db;
}

#endif

#if MC_BOARD_POWER
static uint16_t read_voltage(unsigned gpio) {
    adc_select_input(gpio - 26u);
    (void)adc_read(); /* Discard the first conversion after switching the mux. */
    return ((unsigned)adc_read() * 9900u + 2048u) / 4096u;
}

static void poll_power(McController *mc, uint32_t now) {
    bool charging = false;
#if CAPTAIN_ENABLE_CHARGE
    const bool requested = mc->view.page->battery_charge && !mc->view.setup_requested &&
                           !mc->view.calibration_open;
    if (!requested && charge.enabled) {
        gpio_put(CHARGER_ENABLE, false);
        mc_charge_pause(&charge);
        mc_controller_power(mc, mc->view.supply_mv, mc->view.battery_mv, false);
    }
#endif
    if (now - last_battery < POWER_POLL_MS) return;
    last_battery = now;
    const uint16_t battery = read_voltage(BATTERY_ADC);
    const uint16_t supply = CAPTAIN_ENABLE_CHARGE || mc->view.page->debug_power ? read_voltage(SUPPLY_ADC) : 0;
#if CAPTAIN_ENABLE_CHARGE
    charging = mc_charge_update(&charge, requested, supply, battery, now);
    gpio_put(CHARGER_ENABLE, charging);
#endif
    mc_controller_power(mc, supply, battery, charging);
}
#endif

#if !MC_BOARD_COMPACT

int mc_board_encoder_step(void) {
    static const int8_t transition[] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
    const unsigned position = encoder_position();
    if ((encoder_state ^ position) == 3) encoder_accumulator = 0;
    else encoder_accumulator += transition[encoder_state * 4u + position];
    encoder_state = position;
    const int step = encoder_accumulator / ENCODER_EDGES_PER_DETENT;
    encoder_accumulator %= ENCODER_EDGES_PER_DETENT;
    return step;
}

static void poll_encoder(McController *mc, uint32_t now) {
    const int step = mc_board_encoder_step();
    const bool raw = mc_board_encoder_pressed();
    if (raw != encoder_raw) {
        encoder_raw = raw;
        encoder_changed = now;
    }
    if (now - encoder_changed >= 15) encoder_stable = encoder_raw;
    mc_controller_encoder(mc, step, encoder_stable);
}
#endif

#if MC_BOARD_SEGMENTED
static void poll_menu_dip(McController *mc, uint32_t now) {
    const bool raw = gpio_get(MC_BOARD_MENU_DIP);
    if (raw != menu_dip_raw) {
        menu_dip_raw = raw;
        menu_dip_changed = now;
    }
    /* Let active performance gestures finish before changing how keys are interpreted. */
    if (menu_dip_stable != raw && now - menu_dip_changed >= 30u &&
        !mc->view.held_keys && !mc_board_keys()) {
        menu_dip_stable = raw;
        mc_controller_toggle_menu(mc);
    }
}
#endif

/* DMA feeds the pixel FIFO so an LED change does not block the loop for about 1 ms.
   A change during the previous frame waits for a later call. */
static void update_leds(void) {
    static uint32_t words[PIXEL_COUNT];
    static int channel = -1;
    if (!memcmp(pixels, wanted_pixels, sizeof(pixels)) || !mc_led_ready(&led_timing, time_us_32())) return;
    if (channel < 0) {
        channel = dma_claim_unused_channel(true);
        dma_channel_config config = dma_channel_get_default_config((unsigned)channel);
        channel_config_set_dreq(&config, pio_get_dreq(pio0, pixel_sm, true));
        dma_channel_configure((unsigned)channel, &config, &pio0->txf[pixel_sm], words, 0, false);
    }
    dma_channel_wait_for_finish_blocking((unsigned)channel);
    memcpy(pixels, wanted_pixels, sizeof(pixels));
    unsigned count = 0;
#if MC_BOARD_JACKS
    /* NeoPixel type 6 is RGB order. Pixels follow CH1 and CH2. The third pixel's role is unknown. */
    static const uint8_t pixel_keys[] = {0, 2};
    for (unsigned i = 0; i < sizeof(pixel_keys); ++i) words[count++] = (pixels[pixel_keys[i]][0] & 0xffffffu) << 8;
    words[count++] = 0;
#else
    for (unsigned i = 0; i < MC_BOARD_SWITCH_COUNT; ++i) {
        const unsigned key = switch_slot(i);
        for (unsigned led = 0; led < 3; ++led) {
            const unsigned physical = !MC_BOARD_SEGMENTED && key >= 5 && led ? 3u - led : led;
            const uint32_t rgb = pixels[key][physical], grb = ((rgb & 0x00ff00u) << 8)
                                | ((rgb & 0xff0000u) >> 8) | (rgb & 0xffu);
            words[count++] = grb << 8;
        }
    }
#endif
    dma_channel_transfer_from_buffer_now((unsigned)channel, words, count);
    mc_led_sent(&led_timing, time_us_32(), count);
}

void mc_board_poll(McController *mc, uint32_t now) {
    update_leds();
    sync_midi_output(&mc->view);
#if !CAPTAIN_RAM_TRIAL
    const bool ready = radio_task(&mc->view, now);
#else
    const bool ready = true;
    (void)now;
#endif
    if (ready) {
        const McPort port = mc_view_midi_port(&mc->view);
        midi_rx_rearm();
        const uint32_t written = midi_rx_written();
        if (written - midi_rx_consumed > MIDI_RX_RING_WORDS) {
            /* The gap can split a running-status message. Resume at a fresh status byte. */
            ++midi_overruns;
            midi_rx_consumed = written;
            mc_controller_midi_reset(mc, port);
        }
        for (unsigned budget = 64; budget && midi_rx_consumed != written; --budget) {
            const uint32_t sample = midi_rx_ring[midi_rx_consumed++ % MIDI_RX_RING_WORDS];
            if (sample & UART_UARTDR_OE_BITS) {
                /* The FIFO was full, so bytes after this one were lost. */
                ++midi_overruns;
                mc_controller_midi_reset(mc, port);
            }
            if (sample & (UART_UARTDR_FE_BITS | UART_UARTDR_PE_BITS | UART_UARTDR_BE_BITS))
                mc_controller_midi_reset(mc, port);
            else mc_controller_midi(mc, port, (uint8_t)sample);
        }
        uart_hw_t *uart = uart_get_hw(uart0);
        const uint8_t *next;
        while (uart_is_writable(uart0) && (next = mc_midi_queue_front(&midi_tx))) {
            uart->dr = *next;
            mc_midi_queue_pop(&midi_tx);
        }
        if (midi_tx.panic_pending) mc_midi_queue_panic(&midi_tx);
    }
#if MC_BOARD_JACKS
    mc_jacks_apply(mc->view.settings.jacks);
#endif
#if !MC_BOARD_COMPACT
    if (!mc->view.calibration_open) poll_encoder(mc, now);
    if (!mc->view.calibration_open) mc_expression_inputs_poll(mc, now);
#endif
#if MC_BOARD_POWER
    poll_power(mc, now);
#elif MC_BOARD_SEGMENTED
    poll_menu_dip(mc, now);
#endif
}

void mc_board_enter_setup(void) {
    memset(wanted_pixels, 0, sizeof(wanted_pixels));
    while (memcmp(pixels, wanted_pixels, sizeof(pixels))) update_leds();
    mc_midi_queue_clear(&midi_tx);
#if !MC_BOARD_COMPACT
    mc_expression_inputs_suspend();
#endif
#if CAPTAIN_ENABLE_CHARGE
    gpio_put(CHARGER_ENABLE, false);
    mc_charge_pause(&charge);
#endif
}

void mc_board_show(void *context, const McView *view) {
    (void)context;
    memcpy(wanted_pixels, view->leds, sizeof(wanted_pixels));
    update_leds();
    if (!view->calibration_open) mc_display_view(view);
}
