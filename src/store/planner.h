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
    CB_PLAN_CONFLICT, CB_PLAN_WIP_LIMIT, CB_PLAN_TOO_LARGE, CB_PLAN_EXHAUSTED, CB_PLAN_IO,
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
typedef struct cb_position_anchor { const char *before; const char *after; } cb_position_anchor;
typedef struct cb_limit_update { int present; uint64_t value; } cb_limit_update; /* zero means unlimited */
cb_plan_status cb_plan_column_add(const cb_store_core *,cb_random_fn,void *,const char *board_id,
    cb_expected_revision,cb_slice name,uint64_t limit,cb_position_anchor,cb_plan **out,uint64_t *actual);
cb_plan_status cb_plan_column_update(const cb_store_core *,const char *board_id,const char *column_id,
    cb_expected_revision,const cb_slice *name,cb_limit_update,cb_plan **out,uint64_t *actual);
cb_plan_status cb_plan_column_move(const cb_store_core *,const char *board_id,const char *column_id,
    cb_expected_revision,cb_position_anchor,cb_plan **out,uint64_t *actual);
typedef cb_fs_status (*cb_clock_fn)(void *ctx,char out[21]);
cb_plan_status cb_plan_column_delete(const cb_store_core *,const char *board_id,const char *column_id,
    cb_expected_revision,const char *destination_column,cb_clock_fn,void *,cb_plan **out,uint64_t *actual);
cb_plan_status cb_plan_label_add(const cb_store_core *,cb_random_fn,void *,const char *board_id,
    cb_expected_revision,cb_slice name,cb_plan **out,uint64_t *actual);
cb_plan_status cb_plan_label_update(const cb_store_core *,const char *board_id,const char *label_id,
    cb_expected_revision,cb_slice name,cb_plan **out,uint64_t *actual);
cb_plan_status cb_plan_label_delete(const cb_store_core *,const char *board_id,const char *label_id,
    cb_expected_revision,cb_clock_fn,void *,cb_plan **out,uint64_t *actual);
typedef struct cb_card_create_request {
    const char *column_id;
    cb_slice title,description;
    const char *const *labels; size_t label_count;
    const cb_slice *assignee,*priority,*due_date; /* NULL represents null */
} cb_card_create_request;
cb_plan_status cb_plan_card_create(const cb_store_core *,cb_random_fn,void *,cb_clock_fn,void *,
    const char *board_id,const cb_card_create_request *,cb_plan **out);
typedef struct cb_optional_text_update { int present; const cb_slice *value; } cb_optional_text_update;
typedef struct cb_checklist_update_item { const char *id; cb_slice text; int completed; } cb_checklist_update_item;
typedef struct cb_card_update_request {
    const cb_slice *title,*description;
    int labels_present; const char *const *labels; size_t label_count;
    cb_optional_text_update assignee,priority,due_date;
    int checklist_present; const cb_checklist_update_item *checklist; size_t checklist_count;
} cb_card_update_request;
cb_plan_status cb_plan_card_update(const cb_store_core *,const char *card_id,cb_expected_revision,
    const cb_card_update_request *,cb_random_fn,void *,cb_clock_fn,void *,cb_plan **out,uint64_t *actual);
cb_plan_status cb_plan_card_move(const cb_store_core *,const char *card_id,cb_expected_revision,
    const char *destination_column,cb_position_anchor,cb_clock_fn,void *,cb_plan **out,uint64_t *actual);
cb_plan_status cb_plan_card_delete(const cb_store_core *,const char *card_id,cb_expected_revision,
    cb_plan **out,uint64_t *actual);
cb_plan_status cb_plan_execute(cb_store_core *,cb_plan *,cb_plan_result *out);
void cb_plan_destroy(cb_plan *);
#endif
