#include "hardware.h"
#include "ff.h"
#include "diskio.h"

DSTATUS disk_status(BYTE drive) { return drive || !mc_disk_blocks() ? STA_NOINIT : 0; }
DSTATUS disk_initialize(BYTE drive) { return disk_status(drive); }

DRESULT disk_read(BYTE drive, BYTE *data, LBA_t lba, UINT count) {
    if (drive || !count || count > mc_disk_blocks()) return RES_PARERR;
    return mc_disk_read(lba, 0, data, count * MC_DISK_BLOCK_SIZE) ? RES_OK : RES_ERROR;
}

DRESULT disk_write(BYTE drive, const BYTE *data, LBA_t lba, UINT count) {
    if (drive || !count || count > mc_disk_blocks()) return RES_PARERR;
    return mc_disk_write(lba, 0, data, count * MC_DISK_BLOCK_SIZE) ? RES_OK : RES_ERROR;
}

DRESULT disk_ioctl(BYTE drive, BYTE command, void *data) {
    if (drive) return RES_PARERR;
    switch (command) {
        case CTRL_SYNC: return mc_disk_sync() ? RES_OK : RES_ERROR;
        case GET_SECTOR_COUNT: *(LBA_t *)data = mc_disk_blocks(); return RES_OK;
        case GET_SECTOR_SIZE: *(WORD *)data = MC_DISK_BLOCK_SIZE; return RES_OK;
        case GET_BLOCK_SIZE: *(DWORD *)data = CAPTAIN_RAM_TRIAL ? 1 : 8; return RES_OK;
        default: return RES_PARERR;
    }
}

