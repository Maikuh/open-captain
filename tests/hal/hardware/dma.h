#ifndef CAPTAIN_TEST_DMA_H
#define CAPTAIN_TEST_DMA_H

#include <stdbool.h>
#include <stdint.h>

enum dma_channel_transfer_size { DMA_SIZE_8 };
typedef struct { unsigned size; } dma_channel_config;

int dma_claim_unused_channel(bool required);
dma_channel_config dma_channel_get_default_config(unsigned channel);
void channel_config_set_transfer_data_size(dma_channel_config *config, enum dma_channel_transfer_size size);
void channel_config_set_dreq(dma_channel_config *config, unsigned dreq);
void dma_channel_configure(unsigned channel, const dma_channel_config *config, volatile void *write,
                           const volatile void *read, uint32_t count, bool trigger);
void dma_channel_transfer_from_buffer_now(unsigned channel, const volatile void *read, uint32_t count);
void dma_channel_wait_for_finish_blocking(unsigned channel);
bool dma_channel_is_busy(unsigned channel);

#endif
