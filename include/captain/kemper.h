#ifndef CAPTAIN_KEMPER_H
#define CAPTAIN_KEMPER_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool connected, tuner, rig_known, bank_known;
    uint8_t bank, note;
    int8_t cents;
    uint16_t rig;
    uint8_t effect_known, effect_enabled;
    uint32_t sensed_at, next_beacon;
    char name[32];
} McKemper;

void mc_kemper_init(McKemper *kemper, uint32_t now);
void mc_kemper_set_rig(McKemper *kemper, unsigned rig);
bool mc_kemper_receive(McKemper *kemper, const uint8_t *message, unsigned length, uint32_t now);
unsigned mc_kemper_tick(McKemper *kemper, uint32_t now, uint8_t message[13]);
int mc_kemper_effect_for_cc(unsigned number);

#endif
