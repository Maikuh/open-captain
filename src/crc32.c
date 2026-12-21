#include "captain/crc32.h"

uint32_t mc_crc32(const void *data, unsigned size) {
    const uint8_t *bytes = data;
    uint32_t crc = UINT32_MAX;
    while (size--) {
        crc ^= *bytes++;
        for (unsigned bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (crc & 1u ? 0xedb88320u : 0u);
    }
    return ~crc;
}
