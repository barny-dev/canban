#include "journal_writer.h"
#include "canban/journal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define SEGMENT_TARGET (16u * 1024u * 1024u)

static cb_fs_status write_all(cb_fs *fs, cb_fs_handle h, const unsigned char *p, size_t n)
{
    while (n) {
        size_t written=0;
        cb_fs_status s=fs->write(fs->ctx,h,p,n,&written);
        if (s != CB_FS_OK) return s;
        if (!written || written > n) return CB_FS_IO;
        p += written; n -= written;
    }
    return CB_FS_OK;
}
cb_writer_status cb_writer_init(cb_journal_writer *w, cb_fs *fs, cb_fs_handle h,
                                uint64_t segment, uint64_t sequence, uint64_t size)
{
    if (!w || !fs || !fs->open || !fs->write || !fs->flush || !fs->close || !fs->sync_dir ||
        !segment || segment > CB_JOURNAL_MAX_SEGMENT || sequence > CB_JOURNAL_MAX_SEQUENCE ||
        size < CB_JOURNAL_HEADER_SIZE) return CB_WRITER_INVALID;
    *w=(cb_journal_writer){fs,h,segment,sequence,size,0};
    return CB_WRITER_OK;
}
cb_writer_status cb_writer_append(cb_journal_writer *w, const void *payload,
                                  size_t length, uint64_t *sequence)
{
    if (sequence) *sequence=0;
    if (!w || !w->fs || !sequence || (!payload && length)) return CB_WRITER_INVALID;
    if (w->poisoned) return CB_WRITER_OUTCOME_UNKNOWN;
    if (length > CB_JOURNAL_MAX_PAYLOAD) return CB_WRITER_TOO_LARGE;
    if (w->sequence == CB_JOURNAL_MAX_SEQUENCE) return CB_WRITER_EXHAUSTED;
    size_t total=length+CB_JOURNAL_RECORD_OVERHEAD, written=0;
    unsigned char *record=malloc(total);
    if (!record) return CB_WRITER_NO_MEMORY;
    if (cb_journal_record_encode(record,total,w->sequence+1,payload,length,&written) != CB_JOURNAL_OK) {
        free(record); return CB_WRITER_INVALID;
    }
    int rotate = w->size > CB_JOURNAL_HEADER_SIZE &&
                 (w->size > SEGMENT_TARGET || total > SEGMENT_TARGET-w->size);
    if (rotate && w->segment == CB_JOURNAL_MAX_SEGMENT) { free(record); return CB_WRITER_EXHAUSTED; }
    cb_fs *fs=w->fs;
    if (rotate) {
        char path[40]; unsigned char header[CB_JOURNAL_HEADER_SIZE]; cb_fs_handle next=-1;
        (void)snprintf(path,sizeof(path),"journal/%012llu.log",(unsigned long long)(w->segment+1));
        (void)cb_journal_header_encode(header,w->segment+1,w->sequence+1);
        /* Creating a segment changes the filesystem even if a later call fails. */
        if (fs->open(fs->ctx,path,CB_FS_CREATE_EXCLUSIVE,&next) != CB_FS_OK) { w->poisoned=1; free(record); return CB_WRITER_OUTCOME_UNKNOWN; }
        if (write_all(fs,next,header,sizeof(header)) != CB_FS_OK || fs->flush(fs->ctx,next) != CB_FS_OK ||
            fs->sync_dir(fs->ctx,"journal") != CB_FS_OK) {
            (void)fs->close(fs->ctx,next); w->poisoned=1; free(record); return CB_WRITER_OUTCOME_UNKNOWN;
        }
        cb_fs_status close_status=fs->close(fs->ctx,w->file);
        w->file=-1; /* close consumes the handle even when it reports failure */
        if (close_status != CB_FS_OK) {
            (void)fs->close(fs->ctx,next); w->poisoned=1; free(record); return CB_WRITER_OUTCOME_UNKNOWN;
        }
        w->file=next; ++w->segment; w->size=CB_JOURNAL_HEADER_SIZE;
    }
    if (write_all(fs,w->file,record,written) != CB_FS_OK || fs->flush(fs->ctx,w->file) != CB_FS_OK) {
        w->poisoned=1; free(record); return CB_WRITER_OUTCOME_UNKNOWN;
    }
    free(record); w->size += written; ++w->sequence; *sequence=w->sequence;
    return CB_WRITER_OK;
}
cb_writer_status cb_writer_close(cb_journal_writer *w)
{
    if (!w || !w->fs) return CB_WRITER_INVALID;
    cb_fs_status s=w->file == -1 ? CB_FS_OK : w->fs->close(w->fs->ctx,w->file);
    memset(w,0,sizeof(*w));
    return s == CB_FS_OK ? CB_WRITER_OK : CB_WRITER_IO;
}
