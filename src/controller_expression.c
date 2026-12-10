#include "controller_internal.h"

static int expression_cc(const McExpression *exp, unsigned position) {
    const int span = (int)exp->max - exp->min;
    if (exp->curve == MC_EXP_SLOW) return exp->min + span * (int)(position * position) / (127 * 127);
    if (exp->curve == MC_EXP_FAST) {
        const unsigned remaining = 127u - position;
        return exp->min + span * (int)(127u * 127u - remaining * remaining) / (127 * 127);
    }
    return exp->min + span * (int)position / 127;
}

static int pickup_side(const McController *mc, unsigned index, unsigned position) {
    const McExpression *exp = &mc->expressions[index];
    if (!exp->pickup || !exp->channel || exp->min == exp->max || position > 127) return 0;
    const int known = mc->known_cc[exp->channel - 1][exp->cc];
    if (known > 127) return 0;
    const bool reverse = exp->min > exp->max;
    const int target = reverse ? clamp(known, exp->max, exp->min) : clamp(known, exp->min, exp->max);
    const int value = expression_cc(exp, position);
    const int difference = reverse ? target - value : value - target;
    return difference < -1 ? -1 : difference > 1 ? 1 : 0;
}

static void set_expression_cue(McController *mc, unsigned index, int side) {
    const McExpressionZone cue = side < 0 ? MC_EXP_TOE : side > 0 ? MC_EXP_HEEL : MC_EXP_MIDDLE;
    mc->exp_cue[index] = cue;
    if (mc->view.expression_input == index + 1u && mc->view.expression_cue != cue) {
        mc->view.expression_cue = cue;
        mc->dirty = true;
    }
}

void ctl_reset_expression(McController *mc, unsigned index) {
    mc->last_exp[index] = UINT8_MAX;
    mc->exp_acquired[index] = false;
    set_expression_cue(mc, index, pickup_side(mc, index, mc->expression_position[index]));
}

void mc_controller_expression_lost(McController *mc, unsigned index) {
    if (index >= 2) return;
    mc->expression_position[index] = UINT8_MAX;
    ctl_reset_expression(mc, index);
    if (mc->view.expression_input != index + 1u) return;
    const unsigned other = index ^ 1u;
    const unsigned position = mc->expression_position[other];
    mc->view.expression_input = position <= 127u ? (uint8_t)(other + 1u) : 0;
    mc->view.expression_value = position <= 127u ? (uint8_t)((position * 100u + 63u) / 127u) : 0;
    mc->view.expression_cue = position <= 127u ? mc->exp_cue[other] : MC_EXP_MIDDLE;
    if (mc->view.page->display_expression) mc->dirty = true;
}

void mc_controller_expression(McController *mc, unsigned index, unsigned value) {
    if (index >= 2 || value > 127 || mc->view.calibration_open) return;
    const unsigned previous = mc->expression_position[index];
    if (previous != value) {
        mc->expression_position[index] = (uint8_t)value;
        mc->view.expression_input = (uint8_t)(index + 1u);
        mc->view.expression_value = (uint8_t)((value * 100u + 63u) / 127u);
        mc->view.expression_cue = mc->exp_cue[index];
        if (mc->view.page->display_expression) mc->dirty = true;
    }
    const McExpression *expression = &mc->expressions[index];
    const McExpressionZone old_zone = previous > 127 ? MC_EXP_MIDDLE : mc->exp_zone[index];
    const McExpressionZone zone = value <= (old_zone == MC_EXP_HEEL ? 5u : 2u) ? MC_EXP_HEEL :
                                  value >= (old_zone == MC_EXP_TOE ? 122u : 125u) ? MC_EXP_TOE : MC_EXP_MIDDLE;
    mc->exp_zone[index] = zone;
    if (previous <= 127 && zone != old_zone) {
        if (zone == MC_EXP_HEEL) ctl_queue(mc, expression->heel.first);
        else if (zone == MC_EXP_TOE) ctl_queue(mc, expression->toe.first);
    }
    if (!expression->channel) return;
    if (expression->pickup && !mc->exp_acquired[index]) {
        const int side = pickup_side(mc, index, value);
        const int before = pickup_side(mc, index, previous);
        if (side && (previous > 127 || before == side)) {
            set_expression_cue(mc, index, side);
            return;
        }
        mc->exp_acquired[index] = true;
        set_expression_cue(mc, index, 0);
    }
    const int scaled_value = expression_cc(expression, value);
    if (mc->last_exp[index] != (uint8_t)scaled_value) {
        mc->last_exp[index] = (uint8_t)scaled_value;
        ctl_cc_out(mc, expression->channel, expression->cc, (unsigned)scaled_value);
    }
}
