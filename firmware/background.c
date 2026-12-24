#include "hardware.h"

#include "ff.h"

#include <string.h>

/* BACKGROUND.BMP is drawn straight from the setup volume, so the image itself needs no RAM.
   Its sectors are looked up once, because walking the FAT for every row is slow. */

enum { SIZE = MC_BACKGROUND_SIZE, HEADER_BYTES = 54, MAX_COLORS = 256 };
enum { MAX_FILE_BYTES = 1078 + SIZE * SIZE };
enum { MAX_BLOCKS = MAX_FILE_BYTES / MC_DISK_BLOCK_SIZE + 1 };

static FIL file;
static uint16_t sectors[MAX_BLOCKS], palette[MAX_COLORS];
static uint32_t pixels_at;
static unsigned bits;
static bool bottom_up;

static uint32_t read_le(const uint8_t *bytes, unsigned count) {
    uint32_t value = 0;
    for (unsigned i = 0; i < count; ++i) value |= (uint32_t)bytes[i] << (i * 8u);
    return value;
}

static bool read_file(void *data, unsigned size) {
    UINT count;
    return f_read(&file, data, size, &count) == FR_OK && count == size;
}

static bool read_header(void) {
    uint8_t header[HEADER_BYTES];
    if (!read_file(header, sizeof(header)) || header[0] != 'B' || header[1] != 'M') return false;
    const uint32_t info_bytes = read_le(header + 14, 4), height = read_le(header + 22, 4);
    const uint32_t compression = read_le(header + 30, 4), used = read_le(header + 46, 4);
    const unsigned depth = read_le(header + 28, 2);
    pixels_at = read_le(header + 10, 4);
    bottom_up = height == SIZE;
    if (read_le(header + 18, 4) != SIZE || (!bottom_up && height != (uint32_t)-SIZE) || compression ||
        (depth != 4 && depth != 8) || info_bytes < 40 || info_bytes > 124) return false;
    const unsigned colors = used ? used : 1u << depth;
    if (colors > 1u << depth || f_size(&file) > MAX_FILE_BYTES || pixels_at > f_size(&file) ||
        f_size(&file) - pixels_at < SIZE * SIZE * depth / 8u || f_lseek(&file, 14 + info_bytes) != FR_OK) return false;
    memset(palette, 0, sizeof(palette));
    for (unsigned i = 0; i < colors; ++i) {
        uint8_t bgr[4];
        if (!read_file(bgr, sizeof(bgr))) return false;
        palette[i] = (uint16_t)((bgr[2] >> 3) << 11 | (bgr[1] >> 2) << 5 | bgr[0] >> 3);
    }
    bits = depth;
    return true;
}

static bool map_sectors(void) {
    for (unsigned block = 0; block * MC_DISK_BLOCK_SIZE < f_size(&file); ++block) {
        uint8_t first;
        if (f_lseek(&file, block * MC_DISK_BLOCK_SIZE) != FR_OK || !read_file(&first, 1)) return false;
        sectors[block] = (uint16_t)file.sect;
    }
    return true;
}

void mc_background_load(void) {
    bits = 0;
    if (f_open(&file, "BACKGROUND.BMP", FA_READ) != FR_OK) return;
    if (!read_header() || !map_sectors()) bits = 0;
    f_close(&file);
}

bool mc_background_available(void) { return bits != 0; }

bool mc_background_row(unsigned y, uint16_t colors[MC_BACKGROUND_SIZE]) {
    if (!bits || y >= SIZE) return false;
    uint8_t row[SIZE];
    const unsigned stride = SIZE * bits / 8u;
    uint32_t at = pixels_at + (bottom_up ? SIZE - 1u - y : y) * stride;
    for (unsigned used = 0; used < stride;) {
        const unsigned offset = at % MC_DISK_BLOCK_SIZE;
        const unsigned room = MC_DISK_BLOCK_SIZE - offset, size = stride - used < room ? stride - used : room;
        if (!mc_disk_read(sectors[at / MC_DISK_BLOCK_SIZE], offset, row + used, size)) return false;
        used += size;
        at += size;
    }
    for (unsigned x = 0; x < SIZE; ++x)
        colors[x] = palette[bits == 8 ? row[x] : (row[x / 2u] >> (x & 1u ? 0 : 4)) & 15u];
    return true;
}
