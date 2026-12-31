#include "ordering.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdint.h>

int main(void)
{
    uint64_t p, v[3] = {9, 8, 7};
    assert(cb_position_between(0, 0, 0, &p) == CB_ORDER_OK && p == 1024);
    assert(cb_position_between(0, 1, 1024, &p) == CB_ORDER_OK && p == 512);
    assert(cb_position_between(1024, 1, 2048, &p) == CB_ORDER_OK && p == 1536);
    assert(cb_position_between(100, 1, 101, &p) == CB_ORDER_REBALANCE && p == 0);
    assert(cb_position_between(CB_POSITION_MAX, 0, 0, &p) == CB_ORDER_REBALANCE);
    assert(cb_position_between(10, 1, 10, &p) == CB_ORDER_INVALID);
    assert(cb_position_between(0, 1, CB_POSITION_MAX, &p) == CB_ORDER_OK && p == CB_POSITION_MAX / 2);
    assert(cb_position_rebalance(v, 3) == CB_ORDER_OK);
    assert(v[0] == 1024 && v[1] == 2048 && v[2] == 3072);
    assert(cb_position_rebalance(NULL, 0) == CB_ORDER_OK);
    assert(cb_position_rebalance(NULL, 1) == CB_ORDER_INVALID);
    return 0;
}
