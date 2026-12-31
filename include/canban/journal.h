#ifndef CANBAN_JOURNAL_H
#define CANBAN_JOURNAL_H

#include <stddef.h>
#include <stdint.h>

#define CB_JOURNAL_HEADER_SIZE 28u
#define CB_JOURNAL_RECORD_OVERHEAD 20u
#define CB_JOURNAL_MAX_PAYLOAD (64u * 1024u * 1024u)
#define CB_JOURNAL_MAX_SEQUENCE UINT64_C(9007199254740991)
#define CB_JOURNAL_MAX_SEGMENT UINT64_C(999999999999)

typedef enum cb_journal_status {
    CB_JOURNAL_OK,
    CB_JOURNAL_INVALID,
    CB_JOURNAL_TRUNCATED,
    CB_JOURNAL_CORRUPT,
    CB_JOURNAL_TOO_LARGE
} cb_journal_status;

typedef struct cb_journal_record {
    uint64_t sequence;
    const uint8_t *payload; /* borrowed from the input buffer */
    size_t payload_size;
    size_t frame_size;
} cb_journal_record;

uint32_t cb_crc32c(const void *data, size_t size);
cb_journal_status cb_journal_header_encode(uint8_t out[CB_JOURNAL_HEADER_SIZE],
                                           uint64_t segment, uint64_t first_sequence);
cb_journal_status cb_journal_header_decode(const void *data, size_t size,
                                           uint64_t *segment, uint64_t *first_sequence);
/* Encoding writes into caller-owned storage. On failure, *written is zero. */
cb_journal_status cb_journal_record_encode(void *out, size_t capacity, uint64_t sequence,
                                           const void *payload, size_t payload_size,
                                           size_t *written);
/* This checks framing only, not the payload's JSON schema or sequence continuity. */
cb_journal_status cb_journal_record_decode(const void *data, size_t size,
                                           cb_journal_record *out);

#endif
