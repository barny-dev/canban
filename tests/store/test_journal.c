#include "canban/journal.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    uint8_t header[CB_JOURNAL_HEADER_SIZE], frame[128];
    uint64_t segment = 0, first = 0;
    size_t written = 99;
    cb_journal_record record;
    const char payload[] = "{\"changes\":[]}";
    assert(cb_crc32c("123456789", 9) == UINT32_C(0xe3069283));
    assert(cb_crc32c("", 0) == 0);
    assert(cb_journal_header_encode(header, 1, 42) == CB_JOURNAL_OK);
    assert(memcmp(header, "CBJNL001\1\0\0\0\0\0\0\0\52\0\0\0\0\0\0\0", 24) == 0);
    static const uint8_t header_crc[] = {0x09, 0x5b, 0x6d, 0xb7};
    assert(memcmp(header + 24, header_crc, sizeof(header_crc)) == 0);
    for (size_t i = 0; i < sizeof(header); ++i)
        assert(cb_journal_header_decode(header, i, &segment, &first) == CB_JOURNAL_TRUNCATED);
    assert(cb_journal_header_decode(header, sizeof(header), &segment, &first) == CB_JOURNAL_OK);
    assert(segment == 1 && first == 42);
    header[12] ^= 1;
    assert(cb_journal_header_decode(header, sizeof(header), &segment, &first) == CB_JOURNAL_CORRUPT);
    assert(segment == 0 && first == 0);
    assert(cb_journal_header_encode(header, 0, 1) == CB_JOURNAL_INVALID);
    assert(cb_journal_record_encode(frame, sizeof(frame), 42, payload, strlen(payload), &written) == CB_JOURNAL_OK);
    assert(written == strlen(payload) + CB_JOURNAL_RECORD_OVERHEAD);
    assert(memcmp(frame, "CBTX\16\0\0\0\52\0\0\0\0\0\0\0", 16) == 0);
    static const uint8_t record_crc[] = {0x28, 0x44, 0x79, 0x52};
    assert(memcmp(frame + 16, payload, strlen(payload)) == 0);
    assert(memcmp(frame + 16 + strlen(payload), record_crc, sizeof(record_crc)) == 0);
    for (size_t i = 0; i < written; ++i)
        assert(cb_journal_record_decode(frame, i, &record) == CB_JOURNAL_TRUNCATED);
    assert(cb_journal_record_decode(frame, written, &record) == CB_JOURNAL_OK);
    assert(record.sequence == 42 && record.payload_size == strlen(payload));
    assert(record.frame_size == written && memcmp(record.payload, payload, record.payload_size) == 0);
    frame[16] ^= 1;
    assert(cb_journal_record_decode(frame, written, &record) == CB_JOURNAL_CORRUPT);
    assert(record.payload == NULL);
    assert(cb_journal_record_encode(frame, sizeof(frame), 1, payload, CB_JOURNAL_MAX_PAYLOAD + 1u, &written) == CB_JOURNAL_TOO_LARGE);
    assert(written == 0);
    /* A maximum-sized payload is within the format limit, even though this
     * deliberately tiny destination cannot hold the resulting record. */
    assert(cb_journal_record_encode(frame, sizeof(frame), 1, payload, CB_JOURNAL_MAX_PAYLOAD, &written) == CB_JOURNAL_TRUNCATED);
    assert(written == 0);
    puts("journal framing tests passed");
    return 0;
}

