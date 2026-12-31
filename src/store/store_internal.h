#ifndef CANBAN_STORE_INTERNAL_H
#define CANBAN_STORE_INTERNAL_H
#include "canban/store.h"
#include "store_open.h"
struct cb_store { cb_store_core *core; cb_store_options options; int degraded,dirty_since_valid,reclaim_pending,clock_anomaly; uint64_t dirty_transactions,dirty_since,last_clock; };
#endif

