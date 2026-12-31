#include "journal_writer.h"
#include "canban/journal.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdlib.h>
#include <string.h>

typedef struct mock { unsigned char bytes[256]; size_t size; int writes, flushes, syncs, opens, closes; int fail_write, fail_flush, short_write, fail_close; } mock;
static cb_fs_status op(void *p,const char *path,cb_fs_open_mode m,cb_fs_handle *h)
{ mock *x=p; assert(!strcmp(path,"journal/000000000002.log") && m==CB_FS_CREATE_EXCLUSIVE); ++x->opens; *h=2; return CB_FS_OK; }
static cb_fs_status wr(void *p,cb_fs_handle h,const void *data,size_t n,size_t *written)
{
    mock *x=p; (void)h; ++x->writes; *written=0; if (x->fail_write) return CB_FS_IO;
    if (x->short_write && n>3) n=3;
    assert(n <= sizeof(x->bytes)-x->size); memcpy(x->bytes+x->size,data,n); x->size+=n; *written=n; return CB_FS_OK;
}
static cb_fs_status fl(void *p,cb_fs_handle h)
{ mock *x=p; (void)h; ++x->flushes; return x->fail_flush ? CB_FS_IO : CB_FS_OK; }
static cb_fs_status count_write(void *p,cb_fs_handle h,const void *data,size_t n,size_t *written)
{ mock *x=p; (void)h; (void)data; ++x->writes; *written=n; return CB_FS_OK; }
static cb_fs_status cl(void *p,cb_fs_handle h) { mock *x=p; (void)h; ++x->closes; return x->fail_close == x->closes ? CB_FS_IO : CB_FS_OK; }
static cb_fs_status sd(void *p,const char *path) { mock *x=p; assert(!strcmp(path,"journal")); ++x->syncs; return CB_FS_OK; }
static cb_fs make_fs(mock *x) { cb_fs fs={0}; fs.ctx=x; fs.open=op; fs.write=wr; fs.flush=fl; fs.close=cl; fs.sync_dir=sd; return fs; }
int main(void)
{
    mock m={0}; cb_fs fs=make_fs(&m); cb_journal_writer w; uint64_t seq;
    assert(cb_writer_init(&w,&fs,1,1,0,CB_JOURNAL_HEADER_SIZE)==CB_WRITER_OK);
    m.short_write=1;
    assert(cb_writer_append(&w,"{}",2,&seq)==CB_WRITER_OK && seq==1 && m.writes>1 && m.flushes==1);
    cb_journal_record record;
    assert(cb_journal_record_decode(m.bytes,m.size,&record)==CB_JOURNAL_OK && record.sequence==1);
    m.fail_flush=1;
    assert(cb_writer_append(&w,"{}",2,&seq)==CB_WRITER_OUTCOME_UNKNOWN && seq==0);
    int writes=m.writes;
    assert(cb_writer_append(&w,"{}",2,&seq)==CB_WRITER_OUTCOME_UNKNOWN && m.writes==writes);
    assert(cb_writer_close(&w)==CB_WRITER_OK);
    memset(&m,0,sizeof(m)); fs=make_fs(&m);
    assert(cb_writer_init(&w,&fs,1,1,42,16u*1024u*1024u)==CB_WRITER_OK);
    assert(cb_writer_append(&w,"{}",2,&seq)==CB_WRITER_OK && seq==43);
    assert(m.opens==1 && m.syncs==1 && m.flushes==2 && m.closes==1);
    uint64_t segment, first;
    assert(cb_journal_header_decode(m.bytes,m.size,&segment,&first)==CB_JOURNAL_OK && segment==2 && first==43);
    assert(cb_journal_record_decode(m.bytes+CB_JOURNAL_HEADER_SIZE,m.size-CB_JOURNAL_HEADER_SIZE,&record)==CB_JOURNAL_OK && record.sequence==43);
    assert(cb_writer_close(&w)==CB_WRITER_OK);
    /* A record larger than the target occupies an otherwise empty segment;
     * the following record must start a fresh segment. */
    memset(&m,0,sizeof(m)); fs=make_fs(&m); fs.write=count_write;
    size_t large_size=16u*1024u*1024u; char *large=malloc(large_size); assert(large);
    memset(large,'x',large_size);
    assert(cb_writer_init(&w,&fs,1,1,0,CB_JOURNAL_HEADER_SIZE)==CB_WRITER_OK);
    assert(cb_writer_append(&w,large,large_size,&seq)==CB_WRITER_OK && seq==1);
    assert(w.segment==1 && m.opens==0 && w.size==CB_JOURNAL_HEADER_SIZE+large_size+CB_JOURNAL_RECORD_OVERHEAD);
    assert(cb_writer_append(&w,"{}",2,&seq)==CB_WRITER_OK && seq==2);
    assert(w.segment==2 && m.opens==1 && m.syncs==1 && m.flushes==3);
    assert(cb_writer_close(&w)==CB_WRITER_OK); free(large);
    /* A failed close consumes the old handle; shutdown must not close it again. */
    memset(&m,0,sizeof(m)); fs=make_fs(&m); m.fail_close=1;
    assert(cb_writer_init(&w,&fs,1,1,0,16u*1024u*1024u)==CB_WRITER_OK);
    assert(cb_writer_append(&w,"{}",2,&seq)==CB_WRITER_OUTCOME_UNKNOWN && seq==0);
    assert(m.closes==2 && w.poisoned && w.file==-1);
    assert(cb_writer_append(&w,"{}",2,&seq)==CB_WRITER_OUTCOME_UNKNOWN);
    assert(cb_writer_close(&w)==CB_WRITER_OK && m.closes==2);
    return 0;
}

