#include "captain/charge.h"

enum { SUPPLY_MIN_MV = 4000, BATTERY_MIN_MV = 1900, BATTERY_START_MV = 2800,
       BATTERY_CUTOFF_MV = 3050, BATTERY_DROP_MV = 200 };

bool mc_charge_update(McCharge *charge, bool requested, uint16_t supply_mv, uint16_t battery_mv) {
    const bool dropped = charge->previous_battery_mv > battery_mv + BATTERY_DROP_MV;
    charge->previous_battery_mv = battery_mv;
    if (!requested || supply_mv < SUPPLY_MIN_MV || battery_mv < BATTERY_MIN_MV) {
        charge->enabled = false;
    } else if (charge->enabled) {
        charge->enabled = battery_mv <= BATTERY_CUTOFF_MV;
    } else {
        charge->enabled = battery_mv < BATTERY_START_MV && !dropped;
    }
    return charge->enabled;
}
