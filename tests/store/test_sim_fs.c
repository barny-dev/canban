#include "sim_fs.h"
#include "bootstrap.h"
#include "manifest.h"
#include "canban/journal.h"
#include "journal_writer.h"
#include "journal_reader.h"
#include "store_open.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdlib.h>
#include <string.h>
static cb_fs_status random_id(void *ctx,unsigned char *out,size_t n)
{ (void)ctx; for (size_t i=0;i<n;++i) out[i]=(unsigned char)i; return CB_FS_OK; }
static cb_fs_status nonlock_entry(void *ctx,const char *name,cb_fs_entry_type type)
{
    (void)type; unsigned *mask=ctx;
    if (!strcmp(name,"boards")) *mask|=1u;
    else if (!strcmp(name,"journal")) *mask|=2u;
    else if (!strcmp(name,".database.json.init.tmp")) *mask|=4u;
    else if (strcmp(name,"database.lock")) *mask|=8u;
    return CB_FS_OK;
}
static void crash_round(size_t failure,int expect_success)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim);
    cb_fs *fs=cb_sim_fs_interface(sim); cb_fs_handle lock;
    cb_sim_fs_short_writes(sim,3); cb_sim_fs_fail_after(sim,failure);
    if (failure) cb_sim_fs_interrupt_at_fault(sim);
    cb_fs_status result=cb_bootstrap_create(fs,random_id,NULL,&lock);
    if (expect_success) assert(result==CB_FS_OK);
    if (failure) assert(!cb_sim_fs_fault_pending(sim));
    cb_sim_fs_crash(sim);
    cb_fs_handle h; cb_fs_status opened=fs->open(fs->ctx,"database.json",CB_FS_READ,&h);
    if (opened==CB_FS_OK) {
        char buf[512]; size_t n; cb_manifest m;
        assert(fs->read(fs->ctx,h,buf,sizeof(buf),&n)==CB_FS_OK);
        assert(cb_manifest_decode(buf,n,&m)==CB_MANIFEST_OK && m.checkpoint_sequence==0);
        assert(fs->close(fs->ctx,h)==CB_FS_OK);
        assert(fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ,&h)==CB_FS_OK);
        unsigned char bytes[CB_JOURNAL_HEADER_SIZE]; uint64_t segment,seq;
        assert(fs->read(fs->ctx,h,bytes,sizeof(bytes),&n)==CB_FS_OK && n==sizeof(bytes));
        assert(cb_journal_header_decode(bytes,n,&segment,&seq)==CB_JOURNAL_OK && segment==1 && seq==1);
        assert(fs->close(fs->ctx,h)==CB_FS_OK);
    } else assert(opened==CB_FS_NOT_FOUND);
    if (expect_success) assert(opened==CB_FS_OK);
    cb_store_core *store=NULL;
    if (opened==CB_FS_OK) {
        assert(cb_store_open_core(fs,&store)==CB_OPEN_OK && store); cb_store_abort(store);
    } else {
        unsigned nonempty=0; assert(fs->list(fs->ctx,"",nonlock_entry,&nonempty)==CB_FS_OK);
        assert(cb_store_open_core(fs,&store)==CB_OPEN_CORRUPT && !store);
        cb_store_open_status created=cb_store_create_core(fs,random_id,NULL,&store);
        if (nonempty) {
            assert(created==CB_OPEN_EXISTS && !store);
            unsigned after=0; assert(fs->list(fs->ctx,"",nonlock_entry,&after)==CB_FS_OK && after==nonempty);
        }
        else { assert(created==CB_OPEN_OK && store); cb_store_abort(store); }
    }
    cb_sim_fs_destroy(sim);
}
static cb_reader_status count_visit(void *ctx,uint64_t sequence,const void *payload,size_t size)
{
    unsigned *count=ctx; ++*count;
    assert(sequence==1 && size==2 && !memcmp(payload,"{}",2)); return CB_READER_OK;
}
static size_t commit_crash_round(size_t failure)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim);
    cb_fs *fs=cb_sim_fs_interface(sim); cb_fs_handle lock,h;
    assert(cb_bootstrap_create(fs,random_id,NULL,&lock)==CB_FS_OK);
    assert(fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ_WRITE,&h)==CB_FS_OK);
    assert(fs->seek(fs->ctx,h,CB_JOURNAL_HEADER_SIZE)==CB_FS_OK);
    cb_journal_writer writer;
    assert(cb_writer_init(&writer,fs,h,1,0,CB_JOURNAL_HEADER_SIZE)==CB_WRITER_OK);
    cb_sim_fs_short_writes(sim,3); cb_sim_fs_fail_after(sim,failure);
    if (failure) cb_sim_fs_interrupt_at_fault(sim);
    uint64_t seq; cb_writer_status result=cb_writer_append(&writer,"{}",2,&seq);
    size_t calls=cb_sim_fs_calls(sim);
    if (failure) {
        assert(!cb_sim_fs_fault_pending(sim));
        assert(result==CB_WRITER_OUTCOME_UNKNOWN && writer.poisoned && seq==0);
    } else assert(result==CB_WRITER_OK && !writer.poisoned && seq==1);
    cb_sim_fs_crash(sim);
    assert(fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ,&h)==CB_FS_OK);
    cb_reader_result read_result; unsigned count=0;
    assert(cb_journal_read(fs,h,count_visit,&count,&read_result)==CB_READER_OK);
    assert(count<=1 && (result!=CB_WRITER_OK || (count==1 && seq==1)));
    cb_sim_fs_destroy(sim);
    return calls;
}
int main(void)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    cb_fs_handle h; size_t n;
    /* A reported close or unlock failure still consumes the handle. */
    assert(fs->lock(fs->ctx,"lock-test",&h)==CB_FS_OK);
    cb_sim_fs_fail_after(sim,1);
    assert(fs->unlock(fs->ctx,h)==CB_FS_IO && !cb_sim_fs_fault_pending(sim));
    assert(fs->lock(fs->ctx,"lock-test",&h)==CB_FS_OK);
    assert(fs->unlock(fs->ctx,h)==CB_FS_OK);
    assert(fs->open(fs->ctx,"close-test",CB_FS_CREATE_EXCLUSIVE,&h)==CB_FS_OK);
    cb_sim_fs_fail_after(sim,1);
    assert(fs->close(fs->ctx,h)==CB_FS_IO && !cb_sim_fs_fault_pending(sim));
    assert(fs->close(fs->ctx,h)==CB_FS_INVALID);
    cb_sim_fs_destroy(sim);
    sim=cb_sim_fs_create(); assert(sim); fs=cb_sim_fs_interface(sim);
    assert(fs->open(fs->ctx,"a",CB_FS_CREATE_EXCLUSIVE,&h)==CB_FS_OK);
    assert(fs->write(fs->ctx,h,"x",1,&n)==CB_FS_OK && n==1);
    assert(fs->flush(fs->ctx,h)==CB_FS_OK);
    cb_sim_fs_crash(sim);
    assert(fs->read(fs->ctx,h,NULL,0,&n)==CB_FS_INVALID);
    assert(fs->open(fs->ctx,"a",CB_FS_READ,&h)==CB_FS_NOT_FOUND);
    assert(fs->open(fs->ctx,"b",CB_FS_CREATE_EXCLUSIVE,&h)==CB_FS_OK);
    assert(fs->write(fs->ctx,h,"x",1,&n)==CB_FS_OK && n==1);
    assert(fs->sync_dir(fs->ctx,"")==CB_FS_OK);
    cb_sim_fs_crash(sim);
    assert(fs->open(fs->ctx,"b",CB_FS_READ,&h)==CB_FS_OK);
    char c=0; assert(fs->read(fs->ctx,h,&c,1,&n)==CB_FS_OK && n==0);
    cb_sim_fs_destroy(sim);
    /* A crash at a fault boundary ignores even cleanup that synced afterward. */
    sim=cb_sim_fs_create(); assert(sim); fs=cb_sim_fs_interface(sim);
    cb_sim_fs_fail_after(sim,1); cb_sim_fs_interrupt_at_fault(sim);
    assert(fs->open(fs->ctx,"c",CB_FS_CREATE_EXCLUSIVE,&h)==CB_FS_IO);
    assert(!cb_sim_fs_fault_pending(sim));
    assert(fs->open(fs->ctx,"c",CB_FS_CREATE_EXCLUSIVE,&h)==CB_FS_OK);
    assert(fs->write(fs->ctx,h,"ab",2,&n)==CB_FS_OK && n==2);
    assert(fs->flush(fs->ctx,h)==CB_FS_OK && fs->sync_dir(fs->ctx,"")==CB_FS_OK);
    cb_sim_fs_crash(sim);
    assert(fs->open(fs->ctx,"c",CB_FS_READ,&h)==CB_FS_NOT_FOUND);
    assert(fs->open(fs->ctx,"persist",CB_FS_CREATE_EXCLUSIVE,&h)==CB_FS_OK);
    assert(fs->write(fs->ctx,h,"x",1,&n)==CB_FS_OK && n==1);
    assert(fs->flush(fs->ctx,h)==CB_FS_OK && fs->sync_dir(fs->ctx,"")==CB_FS_OK);
    for (size_t i=0;i<2;++i) {
        cb_sim_fs_fail_after(sim,1); cb_sim_fs_interrupt_at_fault(sim);
        assert(fs->open(fs->ctx,"d",CB_FS_CREATE_EXCLUSIVE,&h)==CB_FS_IO && !cb_sim_fs_fault_pending(sim));
        assert(fs->open(fs->ctx,"d",CB_FS_CREATE_EXCLUSIVE,&h)==CB_FS_OK);
        assert(fs->flush(fs->ctx,h)==CB_FS_OK && fs->sync_dir(fs->ctx,"")==CB_FS_OK);
        cb_sim_fs_crash(sim);
        assert(fs->open(fs->ctx,"d",CB_FS_READ,&h)==CB_FS_NOT_FOUND);
        assert(fs->open(fs->ctx,"persist",CB_FS_READ,&h)==CB_FS_OK);
        assert(fs->read(fs->ctx,h,&c,1,&n)==CB_FS_OK && n==1 && c=='x');
        assert(fs->close(fs->ctx,h)==CB_FS_OK);
    }
    cb_sim_fs_destroy(sim);
    sim=cb_sim_fs_create(); assert(sim); fs=cb_sim_fs_interface(sim);
    cb_sim_fs_short_writes(sim,3); cb_sim_fs_fail_after(sim,0);
    assert(cb_bootstrap_create(fs,random_id,NULL,&h)==CB_FS_OK);
    size_t calls=cb_sim_fs_calls(sim); cb_sim_fs_destroy(sim);
    for (size_t i=1;i<=calls;++i) crash_round(i,0);
    crash_round(0,1);
    calls=commit_crash_round(0);
    assert(calls>0);
    for (size_t i=1;i<=calls;++i) (void)commit_crash_round(i);
    return 0;
}

