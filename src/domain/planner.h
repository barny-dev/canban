#ifndef CANBAN_DOMAIN_PLANNER_H
#define CANBAN_DOMAIN_PLANNER_H
#include "canban/domain_types.h"
#include "plan_status.h"
#include <yyjson.h>
#include <stddef.h>
#include <stdint.h>

typedef struct cb_domain_view {
    const void *ctx;
    size_t (*board_count)(const void *);
    size_t (*card_count)(const void *);
    yyjson_val *(*board_at)(const void *,size_t);
    yyjson_val *(*card_at)(const void *,size_t);
} cb_domain_view;
typedef int (*cb_domain_random_fn)(void *,unsigned char *,size_t);
typedef int (*cb_domain_clock_fn)(void *,char [21]);
typedef struct cb_planned_change {
    int is_card,is_delete;
    char board_id[33],card_id[33];
    yyjson_mut_val *image;
} cb_planned_change;
typedef struct cb_domain_plan {
    yyjson_mut_doc *images;
    cb_planned_change *changes;
    size_t change_count;
    char primary[33];
    int no_op;
} cb_domain_plan;
cb_plan_status cb_domain_plan_board_create(const cb_domain_view *,cb_domain_random_fn,void *,cb_slice prefix,
                                     cb_slice name,cb_slice description,cb_domain_plan **out);
cb_plan_status cb_domain_plan_board_create_with_config(const cb_domain_view *,cb_domain_random_fn,void *,cb_slice,cb_slice,cb_slice,
                                     const cb_slice *config,cb_domain_plan **out);
cb_plan_status cb_domain_plan_board_update_with_config(const cb_domain_view *,const char *,cb_expected_revision,
                                     const cb_slice *name,const cb_slice *description,cb_optional_text_update config,
                                     cb_domain_plan **out,uint64_t *actual_revision);
cb_plan_status cb_domain_plan_board_update(const cb_domain_view *,const char *id,cb_expected_revision,
                                     const cb_slice *name,const cb_slice *description,
                                     cb_domain_plan **out,uint64_t *actual_revision);
cb_plan_status cb_domain_plan_board_delete(const cb_domain_view *,const char *id,cb_expected_revision,
                                     cb_domain_plan **out,uint64_t *actual_revision);
cb_plan_status cb_domain_plan_column_add(const cb_domain_view *,cb_domain_random_fn,void *,const char *board_id,
    cb_expected_revision,cb_slice name,uint64_t limit,cb_position_anchor,cb_domain_plan **out,uint64_t *actual);
cb_plan_status cb_domain_plan_column_update(const cb_domain_view *,const char *board_id,const char *column_id,
    cb_expected_revision,const cb_slice *name,cb_limit_update,cb_domain_plan **out,uint64_t *actual);
cb_plan_status cb_domain_plan_column_move(const cb_domain_view *,const char *board_id,const char *column_id,
    cb_expected_revision,cb_position_anchor,cb_domain_plan **out,uint64_t *actual);
cb_plan_status cb_domain_plan_column_delete(const cb_domain_view *,const char *board_id,const char *column_id,
    cb_expected_revision,const char *destination_column,cb_domain_clock_fn,void *,cb_domain_plan **out,uint64_t *actual);
cb_plan_status cb_domain_plan_label_add(const cb_domain_view *,cb_domain_random_fn,void *,const char *board_id,
    cb_expected_revision,cb_slice name,cb_domain_plan **out,uint64_t *actual);
cb_plan_status cb_domain_plan_label_update(const cb_domain_view *,const char *board_id,const char *label_id,
    cb_expected_revision,cb_slice name,cb_domain_plan **out,uint64_t *actual);
cb_plan_status cb_domain_plan_label_delete(const cb_domain_view *,const char *board_id,const char *label_id,
    cb_expected_revision,cb_domain_clock_fn,void *,cb_domain_plan **out,uint64_t *actual);
cb_plan_status cb_domain_plan_card_create(const cb_domain_view *,cb_domain_random_fn,void *,cb_domain_clock_fn,void *,
    const char *board_id,const cb_card_create_request *,cb_domain_plan **out);
cb_plan_status cb_domain_plan_card_update(const cb_domain_view *,const char *card_id,cb_expected_revision,
    const cb_card_update_request *,cb_domain_random_fn,void *,cb_domain_clock_fn,void *,cb_domain_plan **out,uint64_t *actual);
cb_plan_status cb_domain_plan_card_move(const cb_domain_view *,const char *card_id,cb_expected_revision,
    const char *destination_column,cb_position_anchor,cb_domain_clock_fn,void *,cb_domain_plan **out,uint64_t *actual);
cb_plan_status cb_domain_plan_card_delete(const cb_domain_view *,const char *card_id,cb_expected_revision,
    cb_domain_plan **out,uint64_t *actual);
void cb_domain_plan_destroy(cb_domain_plan *);
#endif
