#ifndef CANBAN_COMMIT_H
#define CANBAN_COMMIT_H
#include "journal_writer.h"
#include <stddef.h>
#include <stdint.h>

typedef struct cb_prepared_commit {
    const void *payload;
    size_t payload_size;
    int no_op;
    /* Must not allocate, fail, or perform I/O. It takes ownership of all
     * replacement state prepared by the caller before entering commit. */
    void (*publish)(void *ctx, uint64_t sequence);
    void *publish_ctx;
} cb_prepared_commit;
/* This function does not consume the plan on failure. The caller must discard
 * its prepared replacement state when the outcome is not CB_WRITER_OK. */
cb_writer_status cb_commit_prepared(cb_journal_writer *writer,
                                     const cb_prepared_commit *plan,
                                     uint64_t *sequence);
#endif
