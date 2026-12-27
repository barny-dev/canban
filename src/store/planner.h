#ifndef CANBAN_PLANNER_H
#define CANBAN_PLANNER_H
#include "canban/store.h"
#include "bootstrap.h"
#include "state.h"
#include "store_open.h"
#include <stddef.h>
#include <stdint.h>

typedef enum cb_plan_status {
    CB_PLAN_OK, CB_PLAN_INVALID, CB_PLAN_NOT_FOUND, CB_PLAN_EXISTS,
    CB_PLAN_CONFLICT, CB_PLAN_WIP_LIMIT, CB_PLAN_TOO_LARGE, CB_PLAN_EXHAUSTED, CB_PLAN_IO,
    CB_PLAN_OUTCOME_UNKNOWN, CB_PLAN_NO_MEMORY
} cb_plan_status;
typedef struct cb_plan cb_plan;
typedef struct cb_plan_result {
    uint64_t sequence,actual_revision;
    int no_op;
    char primary_id[33];
} cb_plan_result;
/* Planning does not mutate the supplied state. Store preparation allocates
 * replacement state and encodes the journal before any journal write.
 * A plan must be executed or destroyed before its store is closed. */
cb_plan_status cb_plan_board_create(const cb_store_core *,cb_random_fn,void *,cb_slice prefix,
                                     cb_slice name,cb_slice description,cb_plan **out);
cb_plan_status cb_plan_board_create_with_config(const cb_store_core *,cb_random_fn,void *,cb_slice,cb_slice,cb_slice,
                                     const cb_slice *config,cb_plan **out);
cb_plan_status cb_plan_board_update_with_config(const cb_store_core *,const char *,cb_expected_revision,
                                     const cb_slice *name,const cb_slice *description,cb_optional_text_update config,
                                     cb_plan **out,uint64_t *actual_revision);
cb_plan_status cb_plan_board_update(const cb_store_core *,const char *id,cb_expected_revision,
                                     const cb_slice *name,const cb_slice *description,
                                     cb_plan **out,uint64_t *actual_revision);
cb_plan_status cb_plan_board_delete(const cb_store_core *,const char *id,cb_expected_revision,
                                     cb_plan **out,uint64_t *actual_revision);
cb_plan_status cb_plan_column_add(const cb_store_core *,cb_random_fn,void *,const char *board_id,
    cb_expected_revision,cb_slice name,uint64_t limit,cb_position_anchor,cb_plan **out,uint64_t *actual);
cb_plan_status cb_plan_column_update(const cb_store_core *,const char *board_id,const char *column_id,
    cb_expected_revision,const cb_slice *name,cb_limit_update,cb_plan **out,uint64_t *actual);
cb_plan_status cb_plan_column_move(const cb_store_core *,const char *board_id,const char *column_id,
    cb_expected_revision,cb_position_anchor,cb_plan **out,uint64_t *actual);
cb_plan_status cb_plan_column_delete(const cb_store_core *,const char *board_id,const char *column_id,
    cb_expected_revision,const char *destination_column,cb_clock_fn,void *,cb_plan **out,uint64_t *actual);
cb_plan_status cb_plan_label_add(const cb_store_core *,cb_random_fn,void *,const char *board_id,
    cb_expected_revision,cb_slice name,cb_plan **out,uint64_t *actual);
cb_plan_status cb_plan_label_update(const cb_store_core *,const char *board_id,const char *label_id,
    cb_expected_revision,cb_slice name,cb_plan **out,uint64_t *actual);
cb_plan_status cb_plan_label_delete(const cb_store_core *,const char *board_id,const char *label_id,
    cb_expected_revision,cb_clock_fn,void *,cb_plan **out,uint64_t *actual);
cb_plan_status cb_plan_card_create(const cb_store_core *,cb_random_fn,void *,cb_clock_fn,void *,
    const char *board_id,const cb_card_create_request *,cb_plan **out);
cb_plan_status cb_plan_card_update(const cb_store_core *,const char *card_id,cb_expected_revision,
    const cb_card_update_request *,cb_random_fn,void *,cb_clock_fn,void *,cb_plan **out,uint64_t *actual);
cb_plan_status cb_plan_card_move(const cb_store_core *,const char *card_id,cb_expected_revision,
    const char *destination_column,cb_position_anchor,cb_clock_fn,void *,cb_plan **out,uint64_t *actual);
cb_plan_status cb_plan_card_delete(const cb_store_core *,const char *card_id,cb_expected_revision,
    cb_plan **out,uint64_t *actual);
cb_plan_status cb_plan_execute(cb_store_core *,cb_plan *,cb_plan_result *out);
const char *cb_plan_changes(const cb_plan *,size_t *length);
const char *cb_plan_primary_id(const cb_plan *);
const cb_state *cb_plan_result_state(const cb_plan *,const cb_store_core *);
void cb_plan_destroy(cb_plan *);
#endif
