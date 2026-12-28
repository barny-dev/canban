#include "checkpoint.h"
#include "bootstrap.h"
#include "journal_writer.h"
#include "canban/journal.h"
#include "sim_fs.h"
#include "snapshot.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <string.h>
static cb_fs_status random_id(void *ctx,unsigned char *out,size_t n)
{ (void)ctx; memset(out,1,n); return CB_FS_OK; }
static size_t reclaim_failures;
static size_t run(size_t failure)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    cb_fs_handle lock,h; uint64_t seq; size_t n;
    assert(cb_bootstrap_create(fs,random_id,NULL,&lock)==CB_FS_OK);
    assert(fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ_WRITE,&h)==CB_FS_OK);
    assert(fs->seek(fs->ctx,h,CB_JOURNAL_HEADER_SIZE)==CB_FS_OK);
    cb_journal_writer w; assert(cb_writer_init(&w,fs,h,1,0,CB_JOURNAL_HEADER_SIZE)==CB_WRITER_OK);
    assert(cb_writer_append(&w,"{}",2,&seq)==CB_WRITER_OK);
    w.size=16u*1024u*1024u; /* trigger rotation without allocating a large fixture */
    assert(cb_writer_append(&w,"{}",2,&seq)==CB_WRITER_OK && seq==2 && w.segment==2);
    assert(cb_writer_close(&w)==CB_WRITER_OK);
    const char *dir="boards/01010101010101010101010101010101";
    cb_checkpoint_step steps[]={
        {CB_CHECKPOINT_MKDIR,"boards","boards/01010101010101010101010101010101",NULL,NULL,0},
        {CB_CHECKPOINT_PUT,dir,"boards/01010101010101010101010101010101/board.json","boards/01010101010101010101010101010101/.canban-tmp-0000000000000000000000000000000c","image",5}
    };
    cb_checkpoint_segment segments[]={{1,1}}; cb_manifest m={{0},2};
    memcpy(m.database_id,"01010101010101010101010101010101",33);
    cb_sim_fs_short_writes(sim,3); cb_sim_fs_fail_after(sim,failure);
    if (failure) cb_sim_fs_interrupt_at_fault(sim);
    cb_checkpoint_status status=cb_checkpoint_run(fs,&m,steps,2,segments,1,2);
    size_t calls=cb_sim_fs_calls(sim);
    if (failure) assert(!cb_sim_fs_fault_pending(sim));
    if (!failure) assert(status==CB_CHECKPOINT_OK);
    cb_sim_fs_crash(sim);
    assert(fs->open(fs->ctx,"database.json",CB_FS_READ,&h)==CB_FS_OK);
    char buf[512]; assert(fs->read(fs->ctx,h,buf,sizeof(buf),&n)==CB_FS_OK);
    cb_manifest actual; assert(cb_manifest_decode(buf,n,&actual)==CB_MANIFEST_OK);
    assert(fs->close(fs->ctx,h)==CB_FS_OK);
    assert(actual.checkpoint_sequence==0 || actual.checkpoint_sequence==2);
    assert(fs->open(fs->ctx,"journal/000000000002.log",CB_FS_READ,&h)==CB_FS_OK);
    assert(fs->close(fs->ctx,h)==CB_FS_OK);
    cb_fs_status old=fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ,&h);
    if (actual.checkpoint_sequence==0) assert(old==CB_FS_OK);
    if (old==CB_FS_OK) assert(fs->close(fs->ctx,h)==CB_FS_OK);
    if (actual.checkpoint_sequence==2) {
        assert(fs->open(fs->ctx,"boards/01010101010101010101010101010101/board.json",CB_FS_READ,&h)==CB_FS_OK);
        assert(fs->read(fs->ctx,h,buf,sizeof(buf),&n)==CB_FS_OK && n==5 && !memcmp(buf,"image",5));
        assert(fs->close(fs->ctx,h)==CB_FS_OK);
    }
    if (status==CB_CHECKPOINT_RECLAIM_FAILED) {
        ++reclaim_failures; assert(actual.checkpoint_sequence==2);
        assert(cb_snapshot_remove(fs,"journal","journal/000000000001.log")==CB_FS_OK);
        cb_sim_fs_crash(sim);
        assert(fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ,&h)==CB_FS_NOT_FOUND);
        assert(fs->open(fs->ctx,"journal/000000000002.log",CB_FS_READ,&h)==CB_FS_OK);
        assert(fs->close(fs->ctx,h)==CB_FS_OK);
    }
    cb_sim_fs_destroy(sim); return calls;
}
int main(void)
{
    size_t calls=run(0);
    for (size_t i=1;i<=calls;++i) (void)run(i);
    assert(reclaim_failures>0);
    return 0;
}

