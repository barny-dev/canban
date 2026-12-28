#ifndef CANBAN_PLANNER_INTERNAL_H
#define CANBAN_PLANNER_INTERNAL_H
#include "planner.h"
#include "../domain/planner.h"
struct cb_plan {
    cb_domain_plan *domain;
    cb_state *candidate;
    char *payload;
    size_t size;
    const cb_store_core *origin;
    uint64_t base_sequence;
};
cb_plan_status cb_plan_prepare(const cb_store_core *store,cb_plan *plan);
cb_plan_status cb_plan_writer_status(cb_writer_status status);
#endif
