#include "canban/journal.h"

#include <string.h>

static void put32(uint8_t *p, uint32_t v)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(v >> (8u * i));
}

static void put64(uint8_t *p, uint64_t v)
{
    for (unsigned i = 0; i < 8; ++i) p[i] = (uint8_t)(v >> (8u * i));
}

static uint32_t get32(const uint8_t *p)
{
    uint32_t v = 0;
    for (unsigned i = 0; i < 4; ++i) v |= (uint32_t)p[i] << (8u * i);
    return v;
}

static uint64_t get64(const uint8_t *p)
{
    uint64_t v = 0;
    for (unsigned i = 0; i < 8; ++i) v |= (uint64_t)p[i] << (8u * i);
    return v;
}

uint32_t cb_crc32c(const void *data, size_t size)
{
    const uint8_t *p = data;
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < size; ++i) {
        crc ^= p[i];
        for (unsigned j = 0; j < 8; ++j)
            crc = (crc >> 1) ^ (UINT32_C(0x82f63b78) & (uint32_t)-(int32_t)(crc & 1u));
    }
    return ~crc;
}

cb_journal_status cb_journal_header_encode(uint8_t out[CB_JOURNAL_HEADER_SIZE],
                                           uint64_t segment, uint64_t first_sequence)
{
    if (!out || !segment || segment > CB_JOURNAL_MAX_SEGMENT || !first_sequence ||
        first_sequence > CB_JOURNAL_MAX_SEQUENCE) return CB_JOURNAL_INVALID;
    memcpy(out, "CBJNL001", 8);
    put64(out + 8, segment);
    put64(out + 16, first_sequence);
    put32(out + 24, cb_crc32c(out, 24));
    return CB_JOURNAL_OK;
}

cb_journal_status cb_journal_header_decode(const void *data, size_t size,
                                           uint64_t *segment, uint64_t *first_sequence)
{
    const uint8_t *p = data;
    if (segment) *segment = 0;
    if (first_sequence) *first_sequence = 0;
    if (!data || !segment || !first_sequence) return CB_JOURNAL_INVALID;
    if (size < CB_JOURNAL_HEADER_SIZE) return CB_JOURNAL_TRUNCATED;
    if (memcmp(p, "CBJNL001", 8) || get32(p + 24) != cb_crc32c(p, 24))
        return CB_JOURNAL_CORRUPT;
    uint64_t s = get64(p + 8), q = get64(p + 16);
    if (!s || s > CB_JOURNAL_MAX_SEGMENT || !q || q > CB_JOURNAL_MAX_SEQUENCE)
        return CB_JOURNAL_CORRUPT;
    *segment = s;
    *first_sequence = q;
    return CB_JOURNAL_OK;
}

cb_journal_status cb_journal_record_encode(void *out, size_t capacity, uint64_t sequence,
                                           const void *payload, size_t payload_size,
                                           size_t *written)
{
    uint8_t *p = out;
    if (written) *written = 0;
    if (!out || !written || (!payload && payload_size) || !sequence ||
        sequence > CB_JOURNAL_MAX_SEQUENCE) return CB_JOURNAL_INVALID;
    if (payload_size > CB_JOURNAL_MAX_PAYLOAD) return CB_JOURNAL_TOO_LARGE;
    size_t total = payload_size + CB_JOURNAL_RECORD_OVERHEAD;
    if (capacity < total) return CB_JOURNAL_TRUNCATED;
    memcpy(p, "CBTX", 4);
    put32(p + 4, (uint32_t)payload_size);
    put64(p + 8, sequence);
    if (payload_size) memcpy(p + 16, payload, payload_size);
    put32(p + 16 + payload_size, cb_crc32c(p, 16 + payload_size));
    *written = total;
    return CB_JOURNAL_OK;
}

cb_journal_status cb_journal_record_decode(const void *data, size_t size,
                                           cb_journal_record *out)
{
    const uint8_t *p = data;
    if (out) memset(out, 0, sizeof(*out));
    if (!data || !out) return CB_JOURNAL_INVALID;
    if (size < 16) return CB_JOURNAL_TRUNCATED;
    if (memcmp(p, "CBTX", 4)) return CB_JOURNAL_CORRUPT;
    uint32_t n = get32(p + 4);
    if (n > CB_JOURNAL_MAX_PAYLOAD) return CB_JOURNAL_CORRUPT;
    size_t total = (size_t)n + CB_JOURNAL_RECORD_OVERHEAD;
    if (size < total) return CB_JOURNAL_TRUNCATED;
    uint64_t sequence = get64(p + 8);
    if (!sequence || sequence > CB_JOURNAL_MAX_SEQUENCE ||
        get32(p + 16 + n) != cb_crc32c(p, 16 + n)) return CB_JOURNAL_CORRUPT;
    out->sequence = sequence;
    out->payload = p + 16;
    out->payload_size = n;
    out->frame_size = total;
    return CB_JOURNAL_OK;
}
