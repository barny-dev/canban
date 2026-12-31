#ifndef CANBAN_STORE_H
#define CANBAN_STORE_H
#include "canban/fs.h"
#include "canban/domain_types.h"
#include <stddef.h>
#include <stdint.h>

typedef struct cb_store cb_store;
typedef cb_fs_status (*cb_random_fn)(void *ctx,unsigned char *out,size_t length);
typedef cb_fs_status (*cb_clock_fn)(void *ctx,char out[21]);
typedef cb_fs_status (*cb_monotonic_fn)(void *ctx,uint64_t *seconds);
typedef struct cb_store_options { cb_random_fn random; void *random_ctx; cb_clock_fn clock; void *clock_ctx; cb_monotonic_fn monotonic; void *monotonic_ctx; } cb_store_options;
typedef enum cb_status {
    CB_OK, CB_INVALID_ARGUMENT, CB_NOT_FOUND, CB_ALREADY_EXISTS, CB_CONFLICT, CB_WIP_LIMIT,
    CB_TOO_LARGE, CB_EXHAUSTED, CB_BUSY, CB_IO_ERROR, CB_OUTCOME_UNKNOWN, CB_CORRUPT,
    CB_UNSUPPORTED_VERSION, CB_INTERNAL, CB_REOPEN_REQUIRED
} cb_status;
typedef struct cb_commit_result {
    /* On conflict, actual_revision is the current revision; the expected
     * revision remains available in the caller's command. */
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
/* CB_REOPEN_REQUIRED means close and reopen before further writes or retries;
 * CB_CORRUPT reports terminal corruption. CB_OK permits maintenance retries.
 * A previously successful command remains committed regardless of health. */
cb_status cb_store_health(const cb_store *);
/* Retrieve and clear the latched clock failure, regression or deadline
 * overflow indication, including anomalies handled by a successful poll. */
cb_status cb_store_take_clock_anomaly(cb_store *,int *observed);
/* Call on the single-threaded owner at the deadline, including while idle.
 * Clock read failure, overflow, or regression against a previous observation
 * during this dirty interval attempts a checkpoint immediately. If that
 * attempt fails safely, the deadline remains immediate. Downtime and clock
 * changes between observations cannot be reconstructed. */
cb_status cb_store_poll(cb_store *);
/* Absolute monotonic seconds in the same clock domain as options.monotonic.
 * present is zero when no maintenance is needed. An unknown deadline or a
 * pending reclamation retry is reported as zero, meaning poll immediately.
 * Owners should back off after retryable failures. When health requires reopen
 * or reports corruption, returns that status and clears present and deadline. */
cb_status cb_store_maintenance_deadline(const cb_store *,int *present,uint64_t *deadline);
/* Always consumes the store and attempts both writer close and unlock. A
 * maintenance or release error does not reverse a successful command. */
cb_status cb_store_close(cb_store *);
void cb_commit_result_free(cb_commit_result *);
void cb_query_result_free(cb_query_result *);
#endif

