#include "hardware.h"
#include "hardware/flash.h"
#include "hardware/regs/addressmap.h"
#include "pico/flash.h"
#include "pico/stdlib.h"

#include <string.h>

#define DISK_START 0x080000u
#define DISK_SIZE 0x080000u
#define NO_CACHE UINT32_MAX

static uint32_t cache_base = NO_CACHE;
static bool cache_dirty;
static uint8_t flash_cache[FLASH_SECTOR_SIZE] __attribute__((aligned(4)));
extern char __flash_binary_end;

static bool disk_available(void) {
    return (uintptr_t)&__flash_binary_end <= (uintptr_t)(XIP_BASE + DISK_START) &&
           PICO_FLASH_SIZE_BYTES >= DISK_START + DISK_SIZE;
}

unsigned mc_disk_blocks(void) { return disk_available() ? DISK_SIZE / MC_DISK_BLOCK_SIZE : 0; }

static bool valid_range(unsigned lba, unsigned offset, unsigned length, unsigned *address) {
    if (lba >= mc_disk_blocks() || offset >= MC_DISK_BLOCK_SIZE) return false;
    *address = lba * MC_DISK_BLOCK_SIZE + offset;
    return length <= DISK_SIZE - *address;
}

static void program_cache(void *unused) {
    (void)unused;
    flash_range_erase(DISK_START + cache_base, sizeof(flash_cache));
    flash_range_program(DISK_START + cache_base, flash_cache, sizeof(flash_cache));
}

bool mc_disk_sync(void) {
    if (!cache_dirty) return true;
    if (flash_safe_execute(program_cache, NULL, 1000) != PICO_OK) return false;
    const void *address = (const void *)(XIP_BASE + DISK_START + cache_base);
    if (memcmp(address, flash_cache, sizeof(flash_cache))) return false;
    cache_dirty = false;
    return true;
}

bool mc_disk_read(unsigned lba, unsigned offset, void *data, unsigned length) {
    unsigned address;
    if (!valid_range(lba, offset, length, &address)) return false;
    uint8_t *out = data;
    while (length) {
        const unsigned base = address & ~(FLASH_SECTOR_SIZE - 1u);
        const unsigned skip = address - base;
        const unsigned available = FLASH_SECTOR_SIZE - skip;
        const unsigned size = length < available ? length : available;
        const uint8_t *source = base == cache_base ? flash_cache :
                                (const uint8_t *)(XIP_BASE + DISK_START + base);
        memcpy(out, source + skip, size);
        address += size;
        length -= size;
        out += size;
    }
    return true;
}

bool mc_disk_write(unsigned lba, unsigned offset, const void *data, unsigned length) {
    unsigned address;
    if (!valid_range(lba, offset, length, &address)) return false;
    const uint8_t *input = data;
    while (length) {
        const unsigned base = address & ~(FLASH_SECTOR_SIZE - 1u);
        const unsigned skip = address - base;
        const unsigned available = FLASH_SECTOR_SIZE - skip;
        const unsigned size = length < available ? length : available;
        if (base != cache_base) {
            if (!mc_disk_sync()) return false;
            memcpy(flash_cache, (const void *)(XIP_BASE + DISK_START + base), sizeof(flash_cache));
            cache_base = base;
        }
        if (memcmp(flash_cache + skip, input, size)) {
            memcpy(flash_cache + skip, input, size);
            cache_dirty = true;
        }
        input += size;
        length -= size;
        address += size;
    }
    return true;
}

