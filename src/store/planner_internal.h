#ifndef CANBAN_PLANNER_INTERNAL_H
#define CANBAN_PLANNER_INTERNAL_H
#include "planner.h"
struct cb_plan {
    yyjson_mut_doc *changes;
    cb_state *candidate;
    char *payload;
    size_t size;
    char primary[33];
    int no_op;
    const cb_store_core *origin;
    uint64_t base_sequence;
};
cb_plan_status cb_plan_prepare(const cb_store_core *store,cb_plan *plan);
#endif
