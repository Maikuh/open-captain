#include "hardware.h"
#include "hardware/gpio.h"
#include "hardware/uart.h"
#include "pico/time.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <string.h>

struct uart_inst { int unused; };
static uart_inst_t display_uart;
uart_inst_t *const uart1 = &display_uart;
static unsigned pins, sent;
static uint32_t clock_ms;
static uint8_t last_frame[5];
static bool writable = true;

unsigned uart_init(uart_inst_t *uart, unsigned baud) {
    assert(uart == uart1 && baud == 9600);
    return baud;
}

void gpio_set_function(unsigned pin, enum gpio_function function) {
    assert((pin == 4 || pin == 5) && function == GPIO_FUNC_UART);
    pins |= 1u << pin;
}

bool uart_is_writable(uart_inst_t *uart) {
    assert(uart == uart1);
    return writable;
}

void uart_write_blocking(uart_inst_t *uart, const uint8_t *data, size_t length) {
    assert(uart == uart1 && length == sizeof(last_frame));
    memcpy(last_frame, data, length);
    ++sent;
}

absolute_time_t get_absolute_time(void) { return clock_ms * UINT64_C(1000); }
uint32_t to_ms_since_boot(absolute_time_t time) { return (uint32_t)(time / 1000u); }

static void poll_at(uint32_t now) {
    clock_ms = now;
    mc_display_poll();
}

int main(void) {
    mc_display_init();
    assert(pins == ((1u << 4) | (1u << 5)));
    mc_display_setup(MC_SCREEN_RAM_TRIAL);
    assert(sent == 0);
    poll_at(0);
    assert(sent == 1 && !memcmp(last_frame, "\xa5\x3e\x6d\x7c\x5a", 5));
    poll_at(39);
    assert(sent == 1);
    poll_at(40);
    poll_at(80);
    assert(sent == 3 && !memcmp(last_frame, "\xa5\x3e\x6d\x7c\x5a", 5));
    mc_display_setup(MC_SCREEN_USB_SETUP);
    poll_at(120);
    assert(sent == 3);

    mc_display_setup(MC_SCREEN_EJECTED);
    writable = false;
    poll_at(130);
    assert(sent == 3);
    writable = true;
    poll_at(131);
    assert(sent == 4 && !memcmp(last_frame, "\xa5\x50\x5e\x6e\x5a", 5));

    const McView program = {.has_program = true, .program = 123};
    mc_display_view(&program);
    poll_at(170);
    assert(sent == 4);
    poll_at(171);
    poll_at(211);
    poll_at(251);
    assert(sent == 7 && !memcmp(last_frame, "\xa5\x06\x5b\x4f\x5a", 5));

    const McView picker = {.picker_open = true, .picker_valid = true, .picker_slot = 9};
    mc_display_view(&picker);
    poll_at(291);
    assert(sent == 8 && !memcmp(last_frame, "\xa5\x73\x3f\x6f\x5a", 5));
    return 0;
}
