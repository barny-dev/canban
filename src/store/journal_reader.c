#include "journal_reader.h"
#include "canban/journal.h"
#include <stdlib.h>
#include <string.h>

static cb_reader_status read_exact(cb_fs *fs, cb_fs_handle h, unsigned char *p,
                                   size_t size, size_t *got)
{
    *got=0;
    while (*got < size) {
        size_t n=0;
        if (fs->read(fs->ctx,h,p+*got,size-*got,&n) != CB_FS_OK || n > size-*got)
            return CB_READER_IO;
        if (!n) break;
        *got += n;
    }
    return CB_READER_OK;
}
cb_reader_status cb_journal_read(cb_fs *fs, cb_fs_handle h, cb_reader_visit visit,
                                 void *ctx, cb_reader_result *out)
{
    if (out) memset(out,0,sizeof(*out));
    if (!fs || !fs->read || !fs->seek || !visit || !out) return CB_READER_INVALID;
    if (fs->seek(fs->ctx,h,0) != CB_FS_OK) return CB_READER_IO;
    unsigned char header[CB_JOURNAL_HEADER_SIZE]; size_t got;
    cb_reader_status s=read_exact(fs,h,header,sizeof(header),&got);
    if (s) return s;
    if (got < sizeof(header)) return CB_READER_TORN;
    if (cb_journal_header_decode(header,sizeof(header),&out->segment,&out->first_sequence) != CB_JOURNAL_OK)
        return CB_READER_CORRUPT;
    out->last_sequence=out->first_sequence-1;
    out->valid_bytes=CB_JOURNAL_HEADER_SIZE;
    for (;;) {
        unsigned char prefix[16];
        s=read_exact(fs,h,prefix,sizeof(prefix),&got);
        if (s) return s;
        if (!got) return CB_READER_OK;
        if (got < sizeof(prefix)) return CB_READER_TORN;
        if (memcmp(prefix,"CBTX",4)) return CB_READER_CORRUPT;
        uint32_t n=(uint32_t)prefix[4] | (uint32_t)prefix[5]<<8 |
                   (uint32_t)prefix[6]<<16 | (uint32_t)prefix[7]<<24;
        if (n > CB_JOURNAL_MAX_PAYLOAD) return CB_READER_CORRUPT;
        size_t size=(size_t)n+CB_JOURNAL_RECORD_OVERHEAD;
        unsigned char *buffer=malloc(size);
        if (!buffer) return CB_READER_NO_MEMORY;
        memcpy(buffer,prefix,sizeof(prefix));
        s=read_exact(fs,h,buffer+sizeof(prefix),size-sizeof(prefix),&got);
        if (s) { free(buffer); return s; }
        if (got < size-sizeof(prefix)) {
            /* A damaged length can otherwise hide a complete later record.
             * Look only for evidence; never resume after the damaged frame. */
            size_t available=sizeof(prefix)+got;
            for (size_t i=sizeof(prefix); i+CB_JOURNAL_RECORD_OVERHEAD<=available; ++i) {
                if (memcmp(buffer+i,"CBTX",4)) continue;
                cb_journal_record later;
                if (cb_journal_record_decode(buffer+i,available-i,&later)==CB_JOURNAL_OK &&
                    later.sequence>out->last_sequence+1) {
                    free(buffer); return CB_READER_CORRUPT;
                }
            }
            free(buffer); return CB_READER_TORN;
        }
        uint32_t stored=(uint32_t)buffer[size-4] | (uint32_t)buffer[size-3]<<8 |
                        (uint32_t)buffer[size-2]<<16 | (uint32_t)buffer[size-1]<<24;
        if (stored != cb_crc32c(buffer,size-4)) {
            unsigned char extra; size_t extra_count=0;
            s=read_exact(fs,h,&extra,1,&extra_count); free(buffer);
            if (s) return s;
            return extra_count ? CB_READER_CORRUPT : CB_READER_FINAL_CHECKSUM;
        }
        cb_journal_record record;
        if (cb_journal_record_decode(buffer,size,&record) != CB_JOURNAL_OK ||
            out->last_sequence == CB_JOURNAL_MAX_SEQUENCE || record.sequence != out->last_sequence+1) {
            free(buffer); return CB_READER_CORRUPT;
        }
        if (out->valid_bytes > UINT64_MAX-size) { free(buffer); return CB_READER_CORRUPT; }
        s=visit(ctx,record.sequence,record.payload,record.payload_size);
        if (s) { free(buffer); return s; }
        out->last_sequence=record.sequence;
        out->valid_bytes += size;
        free(buffer);
    }
}
