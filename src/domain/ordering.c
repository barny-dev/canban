#include "ordering.h"

cb_order_status cb_position_between(uint64_t previous, int has_next,
                                    uint64_t next, uint64_t *position)
{
    if (position) *position = 0;
    if (!position || previous > CB_POSITION_MAX ||
        (has_next != 0 && has_next != 1)) return CB_ORDER_INVALID;
    if (!has_next) {
        if (previous > CB_POSITION_MAX - CB_POSITION_GAP) return CB_ORDER_REBALANCE;
        *position = previous + CB_POSITION_GAP;
        return CB_ORDER_OK;
    }
    if (next > CB_POSITION_MAX || next <= previous) return CB_ORDER_INVALID;
    if (next - previous <= 1) return CB_ORDER_REBALANCE;
    *position = previous + (next - previous) / 2;
    return CB_ORDER_OK;
}

cb_order_status cb_position_rebalance(uint64_t *positions, size_t count)
{
    if (!positions && count) return CB_ORDER_INVALID;
    if (count > CB_POSITION_MAX / CB_POSITION_GAP) return CB_ORDER_EXHAUSTED;
    for (size_t i = 0; i < count; ++i)
        positions[i] = ((uint64_t)i + 1) * CB_POSITION_GAP;
    return CB_ORDER_OK;
}
