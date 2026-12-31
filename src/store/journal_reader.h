#ifndef CANBAN_JOURNAL_READER_H
#define CANBAN_JOURNAL_READER_H
#include "canban/fs.h"
#include <stddef.h>
#include <stdint.h>

typedef enum cb_reader_status {
    CB_READER_OK, CB_READER_TORN, CB_READER_FINAL_CHECKSUM, CB_READER_CORRUPT, CB_READER_IO,
    CB_READER_NO_MEMORY, CB_READER_INVALID
} cb_reader_status;
typedef cb_reader_status (*cb_reader_visit)(void *, uint64_t, const void *, size_t);
typedef struct cb_reader_result {
    uint64_t segment, first_sequence, last_sequence, valid_bytes;
} cb_reader_result;
/* Validates framing and consecutive sequence numbers; callback validates schema
 * and applies replay. TORN is only a framing diagnosis: the recovery policy
 * decides whether it is permissible to truncate this segment. */
cb_reader_status cb_journal_read(cb_fs *fs, cb_fs_handle file,
                                 cb_reader_visit visit, void *ctx,
                                 cb_reader_result *out);
#endif
