#ifndef CANBAN_RECOVERY_H
#define CANBAN_RECOVERY_H
#include "journal_reader.h"
#include <stdint.h>

typedef struct cb_recovery_result {
    uint64_t active_segment;
    uint64_t active_size;
    uint64_t last_sequence;
    int reclaim_pending;
} cb_recovery_result;
/* Caller holds the database lock and passes a visitor that applies changes to
 * unpublished state. On any failure that state must be discarded. The visitor
 * validates payload schema and all final state invariants before publication. */
cb_reader_status cb_recover_journal(cb_fs *fs, uint64_t checkpoint,
                                    cb_reader_visit visit, void *ctx,
                                    cb_recovery_result *out);
#endif
