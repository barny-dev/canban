#include "journal_reader.h"
#include "canban/journal.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <string.h>
typedef struct mock { unsigned char bytes[256]; size_t size, offset; } mock;
static cb_fs_status seek(void *p,cb_fs_handle h,uint64_t at)
{ mock *m=p; (void)h; if (at>m->size) return CB_FS_IO; m->offset=(size_t)at; return CB_FS_OK; }
static cb_fs_status rd(void *p,cb_fs_handle h,void *buf,size_t n,size_t *got)
{ mock *m=p; (void)h; if (n>3) n=3; if(n>m->size-m->offset) n=m->size-m->offset; memcpy(buf,m->bytes+m->offset,n); m->offset+=n; *got=n; return CB_FS_OK; }
static cb_reader_status visit(void *ctx,uint64_t seq,const void *payload,size_t n)
{ unsigned *count=ctx; ++*count; assert(seq==40+*count && n==2 && !memcmp(payload,"{}",2)); return CB_READER_OK; }
int main(void)
{
    mock m={{0},0,0}; cb_fs fs={0}; fs.ctx=&m; fs.read=rd; fs.seek=seek;
    assert(cb_journal_header_encode(m.bytes,4,41)==CB_JOURNAL_OK); m.size=CB_JOURNAL_HEADER_SIZE;
    size_t n; assert(cb_journal_record_encode(m.bytes+m.size,sizeof(m.bytes)-m.size,41,"{}",2,&n)==CB_JOURNAL_OK); m.size+=n;
    assert(cb_journal_record_encode(m.bytes+m.size,sizeof(m.bytes)-m.size,42,"{}",2,&n)==CB_JOURNAL_OK); m.size+=n;
    size_t complete=m.size; unsigned count=0; cb_reader_result result;
    assert(cb_journal_read(&fs,0,visit,&count,&result)==CB_READER_OK && count==2 && result.last_sequence==42 && result.valid_bytes==complete);
    /* Swallow the second frame exactly to EOF via a corrupted first length. */
    m.bytes[CB_JOURNAL_HEADER_SIZE+4]=(unsigned char)(complete-CB_JOURNAL_HEADER_SIZE-CB_JOURNAL_RECORD_OVERHEAD);
    count=0; assert(cb_journal_read(&fs,0,visit,&count,&result)==CB_READER_CORRUPT && count==0);
    m.bytes[CB_JOURNAL_HEADER_SIZE+4]=2;
    --m.size; count=0;
    assert(cb_journal_read(&fs,0,visit,&count,&result)==CB_READER_TORN && count==1 && result.last_sequence==41);
    m.size=complete; m.bytes[CB_JOURNAL_HEADER_SIZE+16]^=1; count=0;
    assert(cb_journal_read(&fs,0,visit,&count,&result)==CB_READER_CORRUPT && count==0);
    return 0;
}
