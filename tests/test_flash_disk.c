/* Compiled in so a simulated reboot can drop the driver's RAM state. */
#include "flash_disk.c"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <limits.h>
#include <setjmp.h>
#include <stdio.h>

#define FLASH_BYTES 0x100000u
#define SECTOR_BLOCKS (FLASH_SECTOR_SIZE / MC_DISK_BLOCK_SIZE)

/* 1 MiB of NOR flash: programming clears bits, erasing sets a sector. */
char __flash_binary_end[FLASH_BYTES];
/* Copies of the journal and volume, the only range a disk write may touch. */
#define IMAGE_START RECORD_START
#define IMAGE_SIZE (DISK_START + DISK_SIZE - RECORD_START)
static char snapshot[IMAGE_SIZE], after_cut[IMAGE_SIZE];
static unsigned erases, disk_erases, programs, operations;
static unsigned cut_at = UINT_MAX;
static bool cut_partial, fed;
static jmp_buf power_lost;

void watchdog_update(void) { fed = true; }

/* Power fails at operation cut_at, optionally after it changed the first half of its range. */
static bool power_fails(void) { return operations++ == cut_at; }

void flash_range_erase(uint32_t offset, size_t count) {
    assert(offset % FLASH_SECTOR_SIZE == 0 && count % FLASH_SECTOR_SIZE == 0);
    /* The play loop's watchdog must be fed before every potentially slow erase. */
    assert(fed);
    fed = false;
    if (power_fails()) {
        if (cut_partial) memset(__flash_binary_end + offset, 0xff, count / 2);
        longjmp(power_lost, 1);
    }
    memset(__flash_binary_end + offset, 0xff, count);
    erases += (unsigned)(count / FLASH_SECTOR_SIZE);
    if (offset >= DISK_START) disk_erases += (unsigned)(count / FLASH_SECTOR_SIZE);
}

void flash_range_program(uint32_t offset, const uint8_t *data, size_t count) {
    assert(offset % FLASH_PAGE_SIZE == 0 && count % FLASH_PAGE_SIZE == 0);
    const size_t programmed = power_fails() ? (cut_partial ? count / 2 : 0) : count;
    for (size_t i = 0; i < programmed; ++i) __flash_binary_end[offset + i] &= (char)data[i];
    if (programmed < count) longjmp(power_lost, 1);
    ++programs;
}

int flash_safe_execute(void (*function)(void *), void *param, uint32_t timeout_ms) {
    (void)timeout_ms;
    function(param);
    return PICO_OK;
}

static void reboot(void) {
    cache_base = NO_CACHE;
    cache_dirty = recovered = fed = false;
    cut_at = UINT_MAX;
    operations = 0;
}

static void pattern(uint8_t *data, unsigned seed) {
    for (unsigned i = 0; i < FLASH_SECTOR_SIZE; ++i) data[i] = (uint8_t)(i * 7u + seed * 31u + (i >> 8));
}

static bool write_sector(unsigned sector, const uint8_t *data) {
    return mc_disk_write(sector * SECTOR_BLOCKS, 0, data, FLASH_SECTOR_SIZE) && mc_disk_sync();
}

static void read_sector(unsigned sector, uint8_t *data) {
    assert(mc_disk_read(sector * SECTOR_BLOCKS, 0, data, FLASH_SECTOR_SIZE));
}

static void save(char *image) { memcpy(image, __flash_binary_end + IMAGE_START, IMAGE_SIZE); }
static void restore(const char *image) { memcpy(__flash_binary_end + IMAGE_START, image, IMAGE_SIZE); }

static bool volume_matches_except(const char *image, unsigned sector) {
    const char *volume = image + (DISK_START - IMAGE_START);
    const unsigned target = sector * FLASH_SECTOR_SIZE, after = target + FLASH_SECTOR_SIZE;
    return !memcmp(__flash_binary_end + DISK_START, volume, target) &&
           !memcmp(__flash_binary_end + DISK_START + after, volume + after, DISK_SIZE - after);
}

/* Interrupted: reboot and expect exactly old or new contents, then a working journal. */
static bool recovered_sector(unsigned sector, const uint8_t *old, const uint8_t *new) {
    static uint8_t back[FLASH_SECTOR_SIZE];
    reboot();
    read_sector(sector, back);
    const bool is_new = !memcmp(back, new, sizeof(back));
    assert(is_new || !memcmp(back, old, sizeof(back)));
    assert(volume_matches_except(snapshot, sector));
    return is_new;
}

static void check_power_cuts(unsigned sector, unsigned seed) {
    static uint8_t old[FLASH_SECTOR_SIZE], new[FLASH_SECTOR_SIZE], later[FLASH_SECTOR_SIZE], back[FLASH_SECTOR_SIZE];
    reboot();
    read_sector(sector, old);
    pattern(new, seed);
    pattern(later, seed + 1);
    const bool full = free_record() == RECORD_COUNT;
    save(snapshot);

    assert(write_sector(sector, new));
    const unsigned total = operations;
    /* Record-log erase when full, slot erase, slot program, then the commit record. */
    const unsigned commit = full ? 3 : 2;
    assert(total > commit + 2);

    for (unsigned cut = 0; cut < total; ++cut) {
        for (unsigned partial = 0; partial < 2; ++partial) {
            restore(snapshot);
            reboot();
            cut_at = cut;
            cut_partial = partial;
            if (!setjmp(power_lost)) {
                write_sector(sector, new);
                assert(!"power stayed on");
            }
            save(after_cut);

            reboot();
            read_sector(sector, back);
            const unsigned recovery = operations;
            const bool is_new = recovered_sector(sector, old, new);
            if (cut > commit) assert(is_new);
            if (cut < commit || (cut == commit && !partial)) assert(!is_new);

            /* Power can fail again while the next boot replays the journal. */
            for (unsigned again = 0; again < recovery; ++again) {
                for (unsigned partial_again = 0; partial_again < 2; ++partial_again) {
                    restore(after_cut);
                    reboot();
                    cut_at = again;
                    cut_partial = partial_again;
                    if (!setjmp(power_lost)) {
                        read_sector(sector, back);
                        assert(!"power stayed on");
                    }
                    assert(recovered_sector(sector, old, new) == is_new);
                }
            }

            assert(write_sector(sector, later));
            read_sector(sector, back);
            assert(!memcmp(back, later, sizeof(back)));
            reboot();
            read_sector(sector, back);
            assert(!memcmp(back, later, sizeof(back)));
        }
    }
    restore(snapshot);
    reboot();
    assert(write_sector(sector, new));
}

static void fill_records(unsigned count) {
    static uint8_t data[FLASH_SECTOR_SIZE];
    reboot();
    for (unsigned i = 0; free_record() != count; ++i) {
        pattern(data, 100 + i);
        assert(write_sector(40 + i % 3, data));
    }
}

static void test_power_cuts(void) {
    /* Fresh log, the second slot, a commit in a page's second half, and a full log. */
    memset(__flash_binary_end + RECORD_START, 0xff, FLASH_SECTOR_SIZE);
    check_power_cuts(0, 1);
    check_power_cuts(1, 2);
    fill_records(4);
    check_power_cuts(2, 3);
    fill_records(RECORD_COUNT);
    check_power_cuts(127, 4);
}

static void test_completed_records_are_not_replayed(void) {
    static uint8_t data[FLASH_SECTOR_SIZE], back[FLASH_SECTOR_SIZE];
    reboot();
    pattern(data, 9);
    assert(write_sector(5, data));
    /* Firmware without the journal, such as a rollback, rewrites the sector directly. */
    memset(__flash_binary_end + DISK_START + 5 * FLASH_SECTOR_SIZE, 0x5a, FLASH_SECTOR_SIZE);
    reboot();
    read_sector(5, back);
    assert(back[0] == 0x5a && back[FLASH_SECTOR_SIZE - 1] == 0x5a);
}

static void test_foreign_journal_bytes(void) {
    static uint8_t data[FLASH_SECTOR_SIZE], back[FLASH_SECTOR_SIZE];
    /* A larger older image may have left code where the journal now lives. */
    for (unsigned i = RECORD_START; i < STATE_START; ++i) __flash_binary_end[i] = (char)(i * 13u + (i >> 7));
    reboot();
    read_sector(6, back);
    pattern(data, 11);
    assert(write_sector(6, data));
    reboot();
    read_sector(6, back);
    assert(!memcmp(back, data, sizeof(back)) && free_record() == 1);
}

static void test_batched_sector_writes(void) {
    uint8_t chunk[MC_DISK_BLOCK_SIZE], back[MC_DISK_BLOCK_SIZE];
    reboot();
    disk_erases = 0;
    /* A host writing one 4 KiB cluster in 512-byte chunks costs one volume erase. */
    for (unsigned block = 0; block < 8; ++block) {
        memset(chunk, (int)block, sizeof(chunk));
        assert(mc_disk_write(16 + block, 0, chunk, sizeof(chunk)));
    }
    assert(disk_erases == 0);
    assert(mc_disk_sync() && disk_erases == 1);
    assert(mc_disk_sync() && disk_erases == 1);
    assert(mc_disk_read(19, 0, back, sizeof(back)) && back[0] == 3 && back[511] == 3);

    /* Moving to another sector writes back the cached one first. */
    memset(chunk, 0x42, sizeof(chunk));
    assert(mc_disk_write(16, 0, chunk, sizeof(chunk)));
    assert(mc_disk_write(24, 0, chunk, sizeof(chunk)) && disk_erases == 2);
    assert(mc_disk_read(16, 0, back, sizeof(back)) && back[0] == 0x42);
    /* Unchanged data does not dirty the cache. */
    assert(mc_disk_sync() && disk_erases == 3);
    assert(mc_disk_write(24, 0, chunk, sizeof(chunk)) && mc_disk_sync() && disk_erases == 3);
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
    test_power_cuts();
    test_completed_records_are_not_replayed();
    /* The journal stays above the executable's space. */
    for (unsigned i = 0; i < RECORD_START; ++i) assert((uint8_t)__flash_binary_end[i] == 0xff);
    assert(RECORD_START == 0x7c000 && SLOT_START == 0x7d000 && STATE_START == 0x7f000);
    test_foreign_journal_bytes();
    puts("Flash disk checks passed");
    return 0;
}
