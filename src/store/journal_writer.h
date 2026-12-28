#ifndef CANBAN_JOURNAL_WRITER_H
#define CANBAN_JOURNAL_WRITER_H
#include "canban/fs.h"
#include <stddef.h>
#include <stdint.h>

typedef enum cb_writer_status {
    CB_WRITER_OK, CB_WRITER_INVALID, CB_WRITER_TOO_LARGE,
    CB_WRITER_EXHAUSTED, CB_WRITER_IO, CB_WRITER_OUTCOME_UNKNOWN, CB_WRITER_NO_MEMORY
} cb_writer_status;

typedef struct cb_journal_writer {
    cb_fs *fs;
    cb_fs_handle file;
    uint64_t segment;
    uint64_t sequence;
    uint64_t size;
    int poisoned;
} cb_journal_writer;

/* The supplied handle must be positioned at the recovered end of segment.
 * Ownership of the handle is transferred to the writer. */
cb_writer_status cb_writer_init(cb_journal_writer *writer, cb_fs *fs,
                                cb_fs_handle handle, uint64_t segment,
                                uint64_t last_sequence, uint64_t file_size);
cb_writer_status cb_writer_append(cb_journal_writer *writer, const void *payload,
                                  size_t length, uint64_t *sequence);
cb_writer_status cb_writer_close(cb_journal_writer *writer);
#endif
