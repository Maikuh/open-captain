#include "captain/kemper.h"

#include <string.h>

static const uint8_t effect_pages[] = {0x32, 0x33, 0x34, 0x35, 0x38, 0x3a, 0x3c, 0x3d};
static const uint8_t effect_cc[] = {17, 18, 19, 20, 22, 24, 27, 29};

int mc_kemper_effect_for_cc(unsigned number) {
    for (unsigned i = 0; i < sizeof(effect_cc); ++i) if (effect_cc[i] == number) return (int)i;
    return -1;
}

void mc_kemper_init(McKemper *k, uint32_t now) {
    memset(k, 0, sizeof(*k));
    k->note = 255;
    k->next_beacon = now;
}

unsigned mc_kemper_tick(McKemper *k, uint32_t now, uint8_t message[13]) {
    if (k->connected && now - k->sensed_at >= 1500) {
        mc_kemper_init(k, now);
    }
    if ((uint32_t)(now - k->next_beacon) >= UINT32_C(0x80000000)) return 0;
    const uint8_t beacon[] = {0xf0, 0, 0x20, 0x33, 2, 0x7f, 0x7e, 0, 0x40, 2,
                              k->connected ? 0x22 : 0x23, 5, 0xf7};
    memcpy(message, beacon, sizeof(beacon));
    k->next_beacon = now + 5000u;
    return sizeof(beacon);
}

void mc_kemper_set_rig(McKemper *k, unsigned rig) {
    k->rig = (uint16_t)rig;
    k->bank = (uint8_t)(rig / 128u);
    k->rig_known = k->bank_known = true;
}

bool mc_kemper_receive(McKemper *k, const uint8_t *m, unsigned length, uint32_t now) {
    if (length == 3 && (m[0] & 0xf0u) == 0xb0 && m[1] == 32) {
        k->bank = m[2];
        k->bank_known = true;
        return true;
    }
    if (length == 2 && (m[0] & 0xf0u) == 0xc0) {
        k->rig = (uint16_t)((k->bank_known ? k->bank * 128u : 0u) + m[1]);
        k->rig_known = true;
        return true;
    }
    if (length < 10 || memcmp(m, (const uint8_t[]){0xf0, 0, 0x20, 0x33}, 4) ||
        m[7] != 0 || m[length - 1] != 0xf7) return false;
    if (m[6] == 0x7e && m[8] == 0x7f) {
        k->sensed_at = now;
        k->connected = true;
        return true;
    }
    if (length < 12) return false;
    if (m[6] == 3 && m[8] == 0 && m[9] == 1) {
        unsigned i = 0;
        while (i < sizeof(k->name) - 1 && i + 10 < length - 1 && m[i + 10]) {
            const uint8_t c = m[i + 10];
            k->name[i++] = c >= 32 && c < 127 ? (char)c : ' ';
        }
        k->name[i] = 0;
        return true;
    }
    if (m[6] != 1 || length != 13) return false;
    const unsigned value = (unsigned)m[10] << 7 | m[11];
    if (m[8] == 0x7f && m[9] == 0x7e) {
        k->tuner = value == 1;
        if (!k->tuner) k->note = 255;
    } else if (m[8] == 0x7d && m[9] == 0x54) {
        k->note = (uint8_t)(value % 12u);
    } else if (m[8] == 0x7c && m[9] == 0x0f) {
        k->cents = (int8_t)(((int)value - 8192) * 50 / 8192);
    } else {
        if (m[9] != 3) return false;
        for (unsigned i = 0; i < sizeof(effect_pages); ++i) {
            if (m[8] != effect_pages[i]) continue;
            const uint8_t bit = (uint8_t)(1u << i);
            k->effect_known |= bit;
            if (value) k->effect_enabled |= bit;
            else k->effect_enabled &= (uint8_t)~bit;
            return true;
        }
        return false;
    }
    return true;
}
