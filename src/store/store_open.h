#ifndef CANBAN_STORE_OPEN_H
#define CANBAN_STORE_OPEN_H
#include "bootstrap.h"
#include "journal_writer.h"
#include "manifest.h"
#include "state.h"

typedef enum cb_store_open_status {
    CB_OPEN_OK, CB_OPEN_INVALID, CB_OPEN_BUSY, CB_OPEN_EXISTS,
    CB_OPEN_IO, CB_OPEN_CORRUPT, CB_OPEN_UNSUPPORTED, CB_OPEN_NO_MEMORY
} cb_store_open_status;
typedef struct cb_store_core {
    cb_fs *fs;
    cb_fs_handle lock;
    cb_manifest manifest;
    cb_state *state;
    cb_journal_writer writer;
    int reclaim_pending;
} cb_store_core;
/* fs must remain alive until cb_store_abort. This internal lifecycle API does
 * not yet provide a checkpointing close or external query/command interface. */
cb_store_open_status cb_store_create_core(cb_fs *fs,cb_random_fn random_bytes,
                                           void *random_ctx,cb_store_core **out);
cb_store_open_status cb_store_open_core(cb_fs *fs,cb_store_core **out);
void cb_store_abort(cb_store_core *store);
#endif
