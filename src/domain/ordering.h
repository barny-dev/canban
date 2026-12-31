#ifndef CANBAN_ORDERING_H
#define CANBAN_ORDERING_H

#include <stddef.h>
#include <stdint.h>

#define CB_POSITION_GAP UINT64_C(1024)
#define CB_POSITION_MAX UINT64_C(9007199254740991)

typedef enum cb_order_status {
    CB_ORDER_OK,
    CB_ORDER_REBALANCE,
    CB_ORDER_INVALID,
    CB_ORDER_EXHAUSTED
} cb_order_status;

/* Zero is the lower sentinel; has_next=false selects append. */
cb_order_status cb_position_between(uint64_t previous, int has_next,
                                    uint64_t next, uint64_t *position);
/* Produce strictly increasing positions in final logical order. */
cb_order_status cb_position_rebalance(uint64_t *positions, size_t count);

#endif
