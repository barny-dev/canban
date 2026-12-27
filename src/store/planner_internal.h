#ifndef CANBAN_PLANNER_INTERNAL_H
#define CANBAN_PLANNER_INTERNAL_H
#include "planner.h"
typedef struct cb_planned_change {
    int is_card,is_delete;
    char board_id[33],card_id[33];
    yyjson_mut_val *image;
} cb_planned_change;
struct cb_plan {
    yyjson_mut_doc *images;
    cb_planned_change *changes;
    size_t change_count;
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
