#include "hardware.h"
#include "captain/state_log.h"
#include "hardware/flash.h"
#include "hardware/regs/addressmap.h"
#include "hardware/watchdog.h"
#include "pico/flash.h"
#include "pico/stdlib.h"

#include <stddef.h>
#include <string.h>

#define DISK_START 0x080000u
#define DISK_SIZE 0x080000u
#define STATE_START (DISK_START - FLASH_SECTOR_SIZE)
/* Sector rewrites go through a journal below page history: a copy of the new
   contents in a rotating slot, then a commit record, then the in-place rewrite.
   Two slots keep each one's wear near that of the busiest FAT sector. */
#define JOURNAL_SLOTS 2u
#define SLOT_START (STATE_START - JOURNAL_SLOTS * FLASH_SECTOR_SIZE)
#define RECORD_START (SLOT_START - FLASH_SECTOR_SIZE)
#define RECORD_MAGIC 0x314a434fu
#define RECORD_COUNT (FLASH_SECTOR_SIZE / sizeof(Record))
#define NO_CACHE UINT32_MAX

typedef struct {
    uint32_t magic, target, slot, data_crc, header_crc;
    /* Cleared after the target holds the slot, so a later boot never replays it. */
    uint32_t done;
    uint32_t unused[2];
} Record;
_Static_assert(FLASH_PAGE_SIZE % sizeof(Record) == 0, "records must not cross flash pages");

typedef struct {
    uint32_t offset;
    bool erase;
    const uint8_t *data;
    uint32_t size;
} FlashWrite;

static uint32_t cache_base = NO_CACHE;
static bool cache_dirty, recovered;
static uint8_t flash_cache[FLASH_SECTOR_SIZE] __attribute__((aligned(4)));
static uint8_t page_buffer[FLASH_PAGE_SIZE] __attribute__((aligned(4)));
extern char __flash_binary_end[];

static bool disk_available(void) {
    return (uintptr_t)__flash_binary_end <= (uintptr_t)(XIP_BASE + RECORD_START) &&
           PICO_FLASH_SIZE_BYTES >= DISK_START + DISK_SIZE;
}

unsigned mc_disk_blocks(void) { return disk_available() ? DISK_SIZE / MC_DISK_BLOCK_SIZE : 0; }

static bool valid_range(unsigned lba, unsigned offset, unsigned length, unsigned *address) {
    if (lba >= mc_disk_blocks() || offset >= MC_DISK_BLOCK_SIZE) return false;
    *address = lba * MC_DISK_BLOCK_SIZE + offset;
    return length <= DISK_SIZE - *address;
}

static const uint8_t *flash_at(uint32_t offset) { return (const uint8_t *)(XIP_BASE + offset); }
static uint32_t record_offset(unsigned index) { return RECORD_START + index * (uint32_t)sizeof(Record); }
static uint32_t slot_offset(uint32_t slot) { return SLOT_START + slot * FLASH_SECTOR_SIZE; }

static uint32_t crc32(const void *data, unsigned size) {
    const uint8_t *bytes = data;
    uint32_t crc = UINT32_MAX;
    while (size--) {
        crc ^= *bytes++;
        for (unsigned bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (crc & 1u ? 0xedb88320u : 0u);
    }
    return ~crc;
}

static void run_flash_write(void *param) {
    const FlashWrite *write = param;
    if (write->erase) flash_range_erase(write->offset, FLASH_SECTOR_SIZE);
    if (write->data) flash_range_program(write->offset, write->data, write->size);
}

static bool flash_write(uint32_t offset, bool erase, const uint8_t *data, uint32_t size) {
    /* A large track save erases many sectors in one call from the play loop. Each erase
       can take 400 ms, so feed the watchdog per erase rather than once per loop. */
    if (erase) watchdog_update();
    FlashWrite write = {offset, erase, data, size};
    if (flash_safe_execute(run_flash_write, &write, 1000) != PICO_OK) return false;
    return !data || !memcmp(flash_at(offset), data, size);
}

/* Reprograms one page with its current bytes plus the new ones; NOR only clears bits. */
static bool program_bytes(uint32_t offset, const void *data, unsigned size) {
    const uint32_t base = offset & ~(FLASH_PAGE_SIZE - 1u);
    memcpy(page_buffer, flash_at(base), sizeof(page_buffer));
    memcpy(page_buffer + (offset - base), data, size);
    return flash_write(base, false, page_buffer, sizeof(page_buffer));
}

static bool erased(const uint8_t *data, unsigned size) {
    while (size--) if (*data++ != 0xff) return false;
    return true;
}

static unsigned free_record(void) {
    unsigned index = 0;
    while (index < RECORD_COUNT && !erased(flash_at(record_offset(index)), sizeof(Record))) ++index;
    return index;
}

static bool pending_record(unsigned index, Record *record) {
    memcpy(record, flash_at(record_offset(index)), sizeof(*record));
    return record->magic == RECORD_MAGIC && record->done == UINT32_MAX &&
           record->header_crc == crc32(record, offsetof(Record, header_crc)) &&
           record->slot < JOURNAL_SLOTS && record->target < DISK_SIZE &&
           record->target % FLASH_SECTOR_SIZE == 0;
}

static bool apply_record(unsigned index, const Record *record) {
    const uint32_t target = DISK_START + record->target, slot = slot_offset(record->slot);
    if (memcmp(flash_at(target), flash_at(slot), FLASH_SECTOR_SIZE)) {
        if (!flash_write(target, true, NULL, 0)) return false;
        /* Copy through RAM: flash cannot be read while it is being programmed. */
        for (uint32_t at = 0; at < FLASH_SECTOR_SIZE; at += FLASH_PAGE_SIZE) {
            memcpy(page_buffer, flash_at(slot + at), sizeof(page_buffer));
            if (!flash_write(target + at, false, page_buffer, sizeof(page_buffer))) return false;
        }
    }
    static const uint32_t done = 0;
    return program_bytes(record_offset(index) + offsetof(Record, done), &done, sizeof(done));
}

/* Finishes a rewrite that lost power after its commit record. */
static bool recover(void) {
    const unsigned free = free_record();
    Record record;
    if (!free || !pending_record(free - 1, &record)) return true;
    /* Only a flash fault leaves a committed slot that fails its checksum: keep the target. */
    if (crc32(flash_at(slot_offset(record.slot)), FLASH_SECTOR_SIZE) != record.data_crc) {
        static const uint32_t done = 0;
        return program_bytes(record_offset(free - 1) + offsetof(Record, done), &done, sizeof(done));
    }
    return apply_record(free - 1, &record);
}

static bool ready(void) { return recovered || (recovered = recover()); }

bool mc_disk_sync(void) {
    if (!cache_dirty) return true;
    if (!recover()) return false;
    recovered = true;
    const uint32_t target = DISK_START + cache_base;
    if (!memcmp(flash_at(target), flash_cache, sizeof(flash_cache))) {
        cache_dirty = false;
        return true;
    }
    unsigned index = free_record();
    if (index == RECORD_COUNT) {
        if (!flash_write(RECORD_START, true, NULL, 0)) return false;
        index = 0;
    }
    Record record = {
        .magic = RECORD_MAGIC,
        .target = cache_base,
        .slot = index % JOURNAL_SLOTS,
        .data_crc = crc32(flash_cache, sizeof(flash_cache)),
        .done = UINT32_MAX,
        .unused = {UINT32_MAX, UINT32_MAX},
    };
    record.header_crc = crc32(&record, offsetof(Record, header_crc));
    if (!flash_write(slot_offset(record.slot), true, flash_cache, sizeof(flash_cache)) ||
        !program_bytes(record_offset(index), &record, sizeof(record)) ||
        !apply_record(index, &record)) return false;
    cache_dirty = false;
    return true;
}

bool mc_disk_read(unsigned lba, unsigned offset, void *data, unsigned length) {
    unsigned address;
    if (!valid_range(lba, offset, length, &address) || !ready()) return false;
    uint8_t *out = data;
    while (length) {
        const unsigned base = address & ~(FLASH_SECTOR_SIZE - 1u);
        const unsigned skip = address - base;
        const unsigned available = FLASH_SECTOR_SIZE - skip;
        const unsigned size = length < available ? length : available;
        const uint8_t *source = base == cache_base ? flash_cache :
                                flash_at(DISK_START + base);
        memcpy(out, source + skip, size);
        address += size;
        length -= size;
        out += size;
    }
    return true;
}

bool mc_disk_write(unsigned lba, unsigned offset, const void *data, unsigned length) {
    unsigned address;
    if (!valid_range(lba, offset, length, &address) || !ready()) return false;
    const uint8_t *input = data;
    while (length) {
        const unsigned base = address & ~(FLASH_SECTOR_SIZE - 1u);
        const unsigned skip = address - base;
        const unsigned available = FLASH_SECTOR_SIZE - skip;
        const unsigned size = length < available ? length : available;
        if (base != cache_base) {
            if (!mc_disk_sync()) return false;
            memcpy(flash_cache, flash_at(DISK_START + base), sizeof(flash_cache));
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


typedef struct {
    unsigned offset;
    bool erase;
    uint8_t page[FLASH_PAGE_SIZE] __attribute__((aligned(4)));
} StateWrite;

static const uint8_t *state_log(void) { return (const uint8_t *)(XIP_BASE + STATE_START); }

static void program_state(void *param) {
    const StateWrite *write = param;
    if (write->erase) flash_range_erase(STATE_START, FLASH_SECTOR_SIZE);
    flash_range_program(STATE_START + write->offset, write->page, FLASH_PAGE_SIZE);
}

int mc_disk_state_load(void) { return disk_available() ? mc_state_log_last(state_log()) : -1; }

bool mc_disk_state_store(uint8_t page) {
    if (!disk_available()) return false;
    if (mc_state_log_last(state_log()) == page) return true;
    static StateWrite write;
    unsigned free = mc_state_log_free(state_log());
    /* Erase only once per sector of records. */
    write.erase = free >= MC_STATE_LOG_SIZE;
    if (write.erase) free = 0;
    write.offset = free & ~(FLASH_PAGE_SIZE - 1u);
    if (write.erase) memset(write.page, 0xff, sizeof(write.page));
    else memcpy(write.page, state_log() + write.offset, sizeof(write.page));
    mc_state_log_record(write.page + (free - write.offset), page);
    watchdog_update();
    if (flash_safe_execute(program_state, &write, 1000) != PICO_OK) return false;
    return mc_state_log_last(state_log()) == page;
}
