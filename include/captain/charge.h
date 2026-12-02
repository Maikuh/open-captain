#ifndef CAPTAIN_CHARGE_H
#define CAPTAIN_CHARGE_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint16_t previous_battery_mv;
    bool enabled;
} McCharge;

/* Supply and battery values are estimated sense voltages in millivolts. */
bool mc_charge_update(McCharge *charge, bool requested, uint16_t supply_mv, uint16_t battery_mv);

#endif
