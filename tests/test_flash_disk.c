#include "hardware.h"
#include "captain/state_log.h"
#include "hardware/flash.h"
#include "pico/flash.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* 1 MiB of NOR flash: programming clears bits, erasing sets a sector. */
char __flash_binary_end[0x100000];
static unsigned erases, programs;
static bool fed;

void watchdog_update(void) { fed = true; }

void flash_range_erase(uint32_t offset, size_t count) {
    assert(offset % FLASH_SECTOR_SIZE == 0 && count % FLASH_SECTOR_SIZE == 0);
    /* The play loop's watchdog must be fed before every potentially slow erase. */
    assert(fed);
    fed = false;
    memset(__flash_binary_end + offset, 0xff, count);
    erases += (unsigned)(count / FLASH_SECTOR_SIZE);
}

void flash_range_program(uint32_t offset, const uint8_t *data, size_t count) {
    assert(offset % FLASH_PAGE_SIZE == 0 && count % FLASH_PAGE_SIZE == 0);
    for (size_t i = 0; i < count; ++i) __flash_binary_end[offset + i] &= (char)data[i];
    ++programs;
}

int flash_safe_execute(void (*function)(void *), void *param, uint32_t timeout_ms) {
    (void)timeout_ms;
    function(param);
    return PICO_OK;
}

static void test_batched_sector_writes(void) {
    uint8_t chunk[MC_DISK_BLOCK_SIZE], back[MC_DISK_BLOCK_SIZE];
    erases = 0;
    /* A host writing one 4 KiB cluster in 512-byte chunks costs one erase. */
    for (unsigned block = 0; block < 8; ++block) {
        memset(chunk, (int)block, sizeof(chunk));
        assert(mc_disk_write(16 + block, 0, chunk, sizeof(chunk)));
    }
    assert(erases == 0);
    assert(mc_disk_sync() && erases == 1);
    assert(mc_disk_sync() && erases == 1);
    assert(mc_disk_read(19, 0, back, sizeof(back)) && back[0] == 3 && back[511] == 3);

    /* Moving to another sector writes back the cached one first. */
    memset(chunk, 0x42, sizeof(chunk));
    assert(mc_disk_write(16, 0, chunk, sizeof(chunk)));
    assert(mc_disk_write(24, 0, chunk, sizeof(chunk)) && erases == 2);
    assert(mc_disk_read(16, 0, back, sizeof(back)) && back[0] == 0x42);
    /* Unchanged data does not dirty the cache. */
    assert(mc_disk_sync() && erases == 3);
    assert(mc_disk_write(24, 0, chunk, sizeof(chunk)) && mc_disk_sync() && erases == 3);
    assert(mc_disk_blocks() == 1024 && !mc_disk_read(1024, 0, back, 1));
}

static void test_page_history(void) {
    memset(__flash_binary_end + 0x7f000, 0xff, FLASH_SECTOR_SIZE);
    erases = 0;
    assert(mc_disk_state_load() == -1);
    for (unsigned i = 0; i < 1100; ++i) assert(mc_disk_state_store((uint8_t)(i % 2 ? 7 : 3)));
    assert(mc_disk_state_load() == 7 && erases == 1);
    const unsigned before = programs;
    assert(mc_disk_state_store(7) && programs == before);
    /* History never touches the FAT volume that starts at 0x80000. */
    for (unsigned i = 0; i < FLASH_SECTOR_SIZE; ++i) assert((uint8_t)__flash_binary_end[0x80000 + i] == 0xff);
}

int main(void) {
    memset(__flash_binary_end, 0xff, sizeof(__flash_binary_end));
    test_page_history();
    test_batched_sector_writes();
    puts("Flash disk checks passed");
    return 0;
}
