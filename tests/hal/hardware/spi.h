#ifndef CAPTAIN_TEST_SPI_H
#define CAPTAIN_TEST_SPI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SPI_SSPICR_RORIC_BITS 1u

typedef struct spi_inst spi_inst_t;
typedef struct { volatile uint32_t dr, icr; } spi_hw_t;
extern spi_inst_t *const spi1;
unsigned spi_init(spi_inst_t *spi, unsigned baud);
int spi_write_blocking(spi_inst_t *spi, const uint8_t *data, size_t length);
bool spi_is_busy(const spi_inst_t *spi);
bool spi_is_readable(const spi_inst_t *spi);
spi_hw_t *spi_get_hw(spi_inst_t *spi);
unsigned spi_get_dreq(spi_inst_t *spi, bool transmit);

#endif
