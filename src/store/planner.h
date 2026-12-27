#ifndef CANBAN_PLANNER_H
#define CANBAN_PLANNER_H
#include "bootstrap.h"
#include "state.h"
#include "store_open.h"
#include <stddef.h>
#include <stdint.h>

typedef struct cb_slice { const char *data; size_t length; } cb_slice;
typedef struct cb_expected_revision { int present; uint64_t value; } cb_expected_revision;
typedef enum cb_plan_status {
    CB_PLAN_OK, CB_PLAN_INVALID, CB_PLAN_NOT_FOUND, CB_PLAN_EXISTS,
    CB_PLAN_CONFLICT, CB_PLAN_TOO_LARGE, CB_PLAN_EXHAUSTED, CB_PLAN_IO,
    CB_PLAN_OUTCOME_UNKNOWN, CB_PLAN_NO_MEMORY
} cb_plan_status;
typedef struct cb_plan cb_plan;
typedef struct cb_plan_result {
    uint64_t sequence,actual_revision;
    int no_op;
    char primary_id[33];
} cb_plan_result;
/* Planning is pure with respect to the supplied state. All result/state memory
 * is prepared before the journal write. A plan must be executed or destroyed
 * before its originating store is closed. */
cb_plan_status cb_plan_board_create(const cb_store_core *,cb_random_fn,void *,cb_slice prefix,
                                     cb_slice name,cb_slice description,cb_plan **out);
cb_plan_status cb_plan_board_update(const cb_store_core *,const char *id,cb_expected_revision,
                                     const cb_slice *name,const cb_slice *description,
                                     cb_plan **out,uint64_t *actual_revision);
cb_plan_status cb_plan_board_delete(const cb_store_core *,const char *id,cb_expected_revision,
                                     cb_plan **out,uint64_t *actual_revision);
cb_plan_status cb_plan_execute(cb_store_core *,cb_plan *,cb_plan_result *out);
void cb_plan_destroy(cb_plan *);
#endif
