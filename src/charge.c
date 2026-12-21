#include "captain/charge.h"

enum { SUPPLY_MIN_MV = 4000, BATTERY_MIN_MV = 1900, BATTERY_START_MV = 2800,
       BATTERY_CUTOFF_MV = 3050, BATTERY_DROP_MV = 200, DELTA_V_MV = 20 };
/* NiMH needs termination that does not rely on the voltage cutoff alone. */
#define MAX_CHARGE_MS (4u * 60u * 60u * 1000u)
#define DELTA_V_HOLDOFF_MS (10u * 60u * 1000u)

static void stop(McCharge *charge, bool lock) {
    charge->enabled = false;
    charge->locked = charge->locked || lock;
    charge->peak_mv = 0;
}

void mc_charge_pause(McCharge *charge) { stop(charge, false); }

bool mc_charge_update(McCharge *charge, bool requested, uint16_t supply_mv, uint16_t battery_mv, uint32_t now) {
    const bool dropped = charge->previous_battery_mv > battery_mv + BATTERY_DROP_MV;
    charge->previous_battery_mv = battery_mv;
    const uint32_t elapsed = charge->updated_at ? now - charge->updated_at : 0;
    charge->updated_at = now ? now : 1;
    if (supply_mv < SUPPLY_MIN_MV) {
        /* Unplugging USB starts a new charge session. */
        charge->locked = false;
        charge->charged_ms = 0;
    }
    if (charge->enabled) {
        charge->charged_ms += elapsed;
        charge->average_mv = (uint16_t)((charge->average_mv * 7u + battery_mv + 4u) / 8u);
        if (charge->average_mv > charge->peak_mv) charge->peak_mv = charge->average_mv;
    }
    if (!requested || supply_mv < SUPPLY_MIN_MV || battery_mv < BATTERY_MIN_MV || charge->locked) {
        stop(charge, false);
    } else if (charge->charged_ms >= MAX_CHARGE_MS) {
        stop(charge, true);
    } else if (charge->enabled) {
        const bool delta_v = charge->charged_ms >= DELTA_V_HOLDOFF_MS &&
                             charge->average_mv + DELTA_V_MV < charge->peak_mv;
        if (delta_v) stop(charge, true);
        else if (battery_mv > BATTERY_CUTOFF_MV) stop(charge, false);
    } else if (battery_mv < BATTERY_START_MV && !dropped) {
        charge->enabled = true;
        charge->average_mv = charge->peak_mv = battery_mv;
    }
    return charge->enabled;
}
