#include "recovery.h"
#include "canban/journal.h"
#include "change_codec.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct segments { uint64_t *ids; size_t len,capacity; int invalid; } segments;
static cb_fs_status collect(void *ctx,const char *name,cb_fs_entry_type type)
{
    segments *s=ctx; size_t n=strlen(name);
    if (type!=CB_FS_FILE || n!=16 || strcmp(name+12,".log")) { s->invalid=1; return CB_FS_OK; }
    uint64_t value=0;
    for (size_t i=0;i<12;++i) {
        if (name[i]<'0' || name[i]>'9') { s->invalid=1; return CB_FS_OK; }
        value=value*10+(unsigned)(name[i]-'0');
    }
    if (!value) { s->invalid=1; return CB_FS_OK; }
    if (s->len==s->capacity) {
        if (s->capacity > SIZE_MAX/2/sizeof(*s->ids)) return CB_FS_IO;
        size_t capacity=s->capacity?s->capacity*2:8;
        uint64_t *next=realloc(s->ids,capacity*sizeof(*next));
        if (!next) return CB_FS_IO;
        s->ids=next; s->capacity=capacity;
    }
    s->ids[s->len++]=value; return CB_FS_OK;
}
static int compare_id(const void *a,const void *b)
{ uint64_t x=*(const uint64_t *)a, y=*(const uint64_t *)b; return (x>y)-(x<y); }
typedef struct replay { uint64_t checkpoint, next; cb_reader_visit visit; void *ctx; } replay;
static cb_reader_status apply(void *ctx,uint64_t seq,const void *data,size_t size)
{
    replay *r=ctx;
    cb_change_status valid=cb_changes_visit(data,size,cb_change_validate_image,NULL);
    if (valid==CB_CHANGE_NO_MEMORY) return CB_READER_NO_MEMORY;
    if (valid!=CB_CHANGE_OK) return CB_READER_CORRUPT;
    if (seq<=r->checkpoint) return CB_READER_OK;
    if (!r->next || seq!=r->next) return CB_READER_CORRUPT;
    cb_reader_status s=r->visit(r->ctx,seq,data,size);
    if (s==CB_READER_OK) r->next=seq==CB_JOURNAL_MAX_SEQUENCE?0:seq+1;
    return s;
}
static cb_reader_status read_header(cb_fs *fs,cb_fs_handle h,uint64_t *seg,uint64_t *first)
{
    unsigned char data[CB_JOURNAL_HEADER_SIZE]; size_t got=0;
    while (got<sizeof(data)) {
        size_t n=0;
        if (fs->read(fs->ctx,h,data+got,sizeof(data)-got,&n)!=CB_FS_OK || n>sizeof(data)-got) return CB_READER_IO;
        if (!n) return CB_READER_TORN;
        got+=n;
    }
    return cb_journal_header_decode(data,sizeof(data),seg,first)==CB_JOURNAL_OK ? CB_READER_OK : CB_READER_CORRUPT;
}
cb_reader_status cb_recover_journal(cb_fs *fs,uint64_t checkpoint,cb_reader_visit visit,
                                    void *ctx,cb_recovery_result *out)
{
    if (out) memset(out,0,sizeof(*out));
    if (!fs || !fs->list || !fs->open || !fs->read || !fs->seek || !fs->close ||
        !fs->truncate || !fs->flush || !fs->unlink || !fs->sync_dir || !visit || !out ||
        checkpoint>CB_JOURNAL_MAX_SEQUENCE) return CB_READER_INVALID;
    segments files={0}; cb_reader_status result=CB_READER_CORRUPT;
    if (fs->list(fs->ctx,"journal",collect,&files)!=CB_FS_OK) { result=CB_READER_IO; goto done; }
    if (files.invalid || !files.len) goto done;
    qsort(files.ids,files.len,sizeof(*files.ids),compare_id);
    replay state={checkpoint,checkpoint==CB_JOURNAL_MAX_SEQUENCE?0:checkpoint+1,visit,ctx};
    uint64_t previous_id=0, previous_last=0, previous_first=0;
    for (size_t i=0;i<files.len;++i) {
        char path[40]; (void)snprintf(path,sizeof(path),"journal/%012llu.log",(unsigned long long)files.ids[i]);
        cb_fs_handle h; cb_fs_status opened=fs->open(fs->ctx,path,CB_FS_READ_WRITE,&h);
        if (opened!=CB_FS_OK) { result=CB_READER_IO; goto done; }
        uint64_t segment=0,first=0;
        cb_reader_status s=read_header(fs,h,&segment,&first);
        if (s==CB_READER_TORN && i+1==files.len && i>0 && files.ids[i]==previous_id+1 &&
            previous_last>=previous_first && previous_last>=checkpoint) {
            if (fs->close(fs->ctx,h)!=CB_FS_OK || fs->unlink(fs->ctx,path)!=CB_FS_OK || fs->sync_dir(fs->ctx,"journal")!=CB_FS_OK) { result=CB_READER_IO; goto done; }
            break;
        }
        if (s!=CB_READER_OK) { (void)fs->close(fs->ctx,h); result=s==CB_READER_TORN?CB_READER_CORRUPT:s; goto done; }
        if (segment!=files.ids[i] || (!previous_id && files.ids[i]>1 && checkpoint==0) ||
            (previous_id && previous_last<previous_first) ||
            (previous_id && files.ids[i]<=previous_id) ||
            (previous_id && first<=previous_last) ||
            (previous_id && files.ids[i]==previous_id+1 && first!=previous_last+1) ||
            (previous_id && files.ids[i]>previous_id+1 && (previous_last>=checkpoint || first>checkpoint+1)) ||
            (!previous_id && first>checkpoint && (checkpoint==CB_JOURNAL_MAX_SEQUENCE || first!=checkpoint+1))) {
            (void)fs->close(fs->ctx,h); goto done;
        }
        cb_reader_result read_result;
        s=cb_journal_read(fs,h,apply,&state,&read_result);
        if ((s==CB_READER_TORN || s==CB_READER_FINAL_CHECKSUM) && i+1==files.len &&
            read_result.last_sequence>=checkpoint) {
            if (fs->truncate(fs->ctx,h,read_result.valid_bytes)!=CB_FS_OK || fs->flush(fs->ctx,h)!=CB_FS_OK) s=CB_READER_IO;
            else s=CB_READER_OK;
        }
        if (fs->close(fs->ctx,h)!=CB_FS_OK && s==CB_READER_OK) s=CB_READER_IO;
        if (s!=CB_READER_OK) { result=s==CB_READER_TORN || s==CB_READER_FINAL_CHECKSUM ? CB_READER_CORRUPT : s; goto done; }
        /* Only a successfully validated successor proves the preceding
         * segment is sealed. A torn last header leaves its predecessor active. */
        if (previous_id && previous_last<=checkpoint) out->reclaim_pending=1;
        previous_id=segment; previous_first=first; previous_last=read_result.last_sequence;
        out->active_segment=segment; out->active_size=read_result.valid_bytes;
        out->last_sequence=previous_last>checkpoint?previous_last:checkpoint;
    }
    result=out->active_segment && previous_last>=checkpoint ? CB_READER_OK : CB_READER_CORRUPT;
done:
    free(files.ids);
    if (result!=CB_READER_OK) memset(out,0,sizeof(*out));
    return result;
}
