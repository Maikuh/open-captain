#ifndef CAPTAIN_TEST_UART_H
#define CAPTAIN_TEST_UART_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct uart_inst uart_inst_t;
extern uart_inst_t *const uart1;
unsigned uart_init(uart_inst_t *uart, unsigned baud);
bool uart_is_writable(uart_inst_t *uart);
void uart_write_blocking(uart_inst_t *uart, const uint8_t *data, size_t length);

#endif
