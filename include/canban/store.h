#ifndef CANBAN_STORE_H
#define CANBAN_STORE_H
#include "canban/fs.h"
#include <stddef.h>
#include <stdint.h>

typedef struct cb_store cb_store;
typedef struct cb_slice { const char *data; size_t length; } cb_slice;
typedef struct cb_expected_revision { int present; uint64_t value; } cb_expected_revision;
typedef struct cb_position_anchor { const char *before; const char *after; } cb_position_anchor;
typedef struct cb_limit_update { int present; uint64_t value; } cb_limit_update;
typedef cb_fs_status (*cb_random_fn)(void *ctx,unsigned char *out,size_t length);
typedef cb_fs_status (*cb_clock_fn)(void *ctx,char out[21]);
typedef cb_fs_status (*cb_monotonic_fn)(void *ctx,uint64_t *seconds);
typedef struct cb_store_options { cb_random_fn random; void *random_ctx; cb_clock_fn clock; void *clock_ctx; cb_monotonic_fn monotonic; void *monotonic_ctx; } cb_store_options;
typedef enum cb_status {
    CB_OK, CB_INVALID_ARGUMENT, CB_NOT_FOUND, CB_ALREADY_EXISTS, CB_CONFLICT, CB_WIP_LIMIT,
    CB_TOO_LARGE, CB_EXHAUSTED, CB_BUSY, CB_IO_ERROR, CB_OUTCOME_UNKNOWN, CB_CORRUPT,
    CB_UNSUPPORTED_VERSION, CB_INTERNAL
} cb_status;
typedef struct cb_card_create_request {
    const char *column_id; cb_slice title,description;
    const char *const *labels; size_t label_count;
    const cb_slice *assignee,*priority,*due_date;
} cb_card_create_request;
typedef struct cb_optional_text_update { int present; const cb_slice *value; } cb_optional_text_update;
typedef struct cb_checklist_update_item { const char *id; cb_slice text; int completed; } cb_checklist_update_item;
typedef struct cb_card_update_request {
    const cb_slice *title,*description;
    int labels_present; const char *const *labels; size_t label_count;
    cb_optional_text_update assignee,priority,due_date;
    int checklist_present; const cb_checklist_update_item *checklist; size_t checklist_count;
} cb_card_update_request;
typedef enum cb_command_kind {
    CB_BOARD_CREATE, CB_BOARD_UPDATE, CB_BOARD_DELETE,
    CB_COLUMN_ADD, CB_COLUMN_UPDATE, CB_COLUMN_MOVE, CB_COLUMN_DELETE,
    CB_LABEL_ADD, CB_LABEL_UPDATE, CB_LABEL_DELETE,
    CB_CARD_CREATE, CB_CARD_UPDATE, CB_CARD_MOVE, CB_CARD_DELETE
} cb_command_kind;
typedef struct cb_command {
    cb_command_kind kind; const char *board_id,*entity_id;
    cb_expected_revision expected;
    union {
        struct { cb_slice prefix,name,description; const cb_slice *config_json; } board_create;
        struct { const cb_slice *name,*description; cb_optional_text_update config_json; } board_update;
        struct { cb_slice name; uint64_t wip_limit; cb_position_anchor anchor; } column_add;
        struct { const cb_slice *name; cb_limit_update limit; } column_update;
        struct { cb_position_anchor anchor; } column_move;
        struct { const char *destination; } column_delete;
        struct { cb_slice name; } label;
        cb_card_create_request card_create;
        cb_card_update_request card_update;
        struct { const char *destination; cb_position_anchor anchor; } card_move;
    } as;
} cb_command;
typedef struct cb_commit_result {
    uint64_t sequence,actual_revision;
    int no_op;
    cb_status maintenance_status; /* commit remains successful if maintenance fails */
    char primary_id[33];
    char *changes_json; size_t changes_length;
    char *primary_json; size_t primary_length;
} cb_commit_result;
typedef enum cb_query_kind { CB_GET_BOARD, CB_LIST_BOARDS, CB_GET_CARD, CB_LIST_CARDS } cb_query_kind;
typedef struct cb_query {
    cb_query_kind kind; const char *id,*board_id,*column_id,*label_id;
    const cb_slice *assignee,*search;
} cb_query;
typedef struct cb_query_result { uint64_t sequence; char *json; size_t length; } cb_query_result;
/* fs is already rooted at the data directory and remains caller-owned. */
cb_status cb_store_create(cb_fs *fs,const cb_store_options *options,cb_store **out);
cb_status cb_store_open(cb_fs *fs,const cb_store_options *options,cb_store **out);
cb_status cb_store_execute(cb_store *,const cb_command *,cb_commit_result *out);
cb_status cb_store_query(cb_store *,const cb_query *,cb_query_result *out);
cb_status cb_store_checkpoint(cb_store *);
/* Call periodically from the single-threaded owner to enforce the idle deadline. */
cb_status cb_store_poll(cb_store *);
/* Absolute monotonic seconds in the same clock domain as options.monotonic.
 * present is zero when clean. An unknown deadline is reported as zero,
 * meaning the owner must poll immediately. */
cb_status cb_store_maintenance_deadline(const cb_store *,int *present,uint64_t *deadline);
cb_status cb_store_close(cb_store *);
void cb_commit_result_free(cb_commit_result *);
void cb_query_result_free(cb_query_result *);
#endif
