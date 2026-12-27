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
    uint64_t sequence;
    int no_op;
} cb_domain_plan;
typedef struct cb_domain_inputs {
    const char *ids; /* id_count consecutive 33-byte, NUL-terminated IDs */
    size_t id_count;
    uint64_t current_sequence;
    char timestamp[21]; /* 20-character UTC timestamp and terminator */
    int has_timestamp;
} cb_domain_inputs;
/* A missing value yields CB_PLAN_INPUT_REQUIRED and identifies the input; the
 * caller can supply it and repeat against the same view. Other errors leave
 * needed as CB_DOMAIN_NOTHING. A successful plan owns all resulting images. */
typedef enum cb_domain_needed { CB_DOMAIN_NOTHING, CB_DOMAIN_ID, CB_DOMAIN_TIME } cb_domain_needed;
cb_plan_status cb_domain_plan_command(const cb_domain_view *,const cb_command *,
    const cb_domain_inputs *,cb_domain_needed *,cb_domain_plan **,uint64_t *actual);
void cb_domain_plan_destroy(cb_domain_plan *);
#endif
