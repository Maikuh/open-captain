#ifndef CAPTAIN_CHARGE_H
#define CAPTAIN_CHARGE_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t updated_at, charged_ms;
    uint16_t previous_battery_mv, average_mv, peak_mv;
    bool enabled, locked;
} McCharge;

/* Supply and battery values are estimated sense voltages in millivolts. A timeout or
   negative delta V ends charging until USB power is removed. */
bool mc_charge_update(McCharge *charge, bool requested, uint16_t supply_mv, uint16_t battery_mv,
                      uint32_t now);

/* Stops charging for a while without restarting the charge limits. */
void mc_charge_pause(McCharge *charge);

#endif
