#include "hardware.h"

#include <string.h>

/* FatFs requires at least 128 sectors to create a FAT volume. */
static uint8_t disk[128u * MC_DISK_BLOCK_SIZE];

unsigned mc_disk_blocks(void) { return sizeof(disk) / MC_DISK_BLOCK_SIZE; }
bool mc_disk_sync(void) { return true; }

static int state_page = -1;
int mc_disk_state_load(void) { return state_page; }
bool mc_disk_state_store(uint8_t page) {
    state_page = page;
    return true;
}

static uint8_t *range(unsigned lba, unsigned offset, unsigned length) {
    if (lba >= mc_disk_blocks() || offset >= MC_DISK_BLOCK_SIZE) return NULL;
    const unsigned begin = lba * MC_DISK_BLOCK_SIZE + offset;
    return length <= sizeof(disk) - begin ? disk + begin : NULL;
}

bool mc_disk_read(unsigned lba, unsigned offset, void *data, unsigned length) {
    const uint8_t *source = range(lba, offset, length);
    if (!source) return false;
    memcpy(data, source, length);
    return true;
}

bool mc_disk_write(unsigned lba, unsigned offset, const void *data, unsigned length) {
    uint8_t *destination = range(lba, offset, length);
    if (!destination) return false;
    memcpy(destination, data, length);
    return true;
}
