#include "commit.h"
#include "bootstrap.h"
#include "sim_fs.h"
#include "canban/journal.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <string.h>
static cb_fs_status random_id(void *ctx,unsigned char *out,size_t n)
{ (void)ctx; memset(out,1,n); return CB_FS_OK; }
static void publish(void *ctx,uint64_t seq) { *(uint64_t *)ctx=seq; }
int main(void)
{
    const char *json="{\"changes\":[{\"type\":\"board\",\"action\":\"put\",\"board_id\":\"0123456789abcdef0123456789abcdef\",\"image\":{\"id\":\"0123456789abcdef0123456789abcdef\",\"prefix\":\"CB\",\"name\":\"Board\",\"description\":\"\",\"revision\":1,\"next_card_number\":1,\"columns\":[{\"id\":\"0123456789abcdef0123456789abcdee\",\"name\":\"Backlog\"}],\"labels\":[]}}]}";
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    cb_fs_handle lock,h; assert(cb_bootstrap_create(fs,random_id,NULL,&lock)==CB_FS_OK);
    assert(fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ_WRITE,&h)==CB_FS_OK);
    assert(fs->seek(fs->ctx,h,CB_JOURNAL_HEADER_SIZE)==CB_FS_OK);
    cb_journal_writer w; assert(cb_writer_init(&w,fs,h,1,0,CB_JOURNAL_HEADER_SIZE)==CB_WRITER_OK);
    uint64_t published=0,seq=9;
    cb_prepared_commit noop={NULL,0,1,NULL,NULL};
    cb_sim_fs_fail_after(sim,0);
    assert(cb_commit_prepared(&w,&noop,&seq)==CB_WRITER_OK && seq==0 && cb_sim_fs_calls(sim)==0);
    cb_prepared_commit invalid={"{}",2,0,publish,&published};
    assert(cb_commit_prepared(&w,&invalid,&seq)==CB_WRITER_INVALID && cb_sim_fs_calls(sim)==0 && !published);
    cb_prepared_commit plan={json,strlen(json),0,publish,&published};
    assert(cb_commit_prepared(&w,&plan,&seq)==CB_WRITER_OK && seq==1 && published==1);
    cb_sim_fs_fail_after(sim,1); published=0;
    assert(cb_commit_prepared(&w,&plan,&seq)==CB_WRITER_OUTCOME_UNKNOWN && !published && !seq);
    assert(cb_commit_prepared(&w,&noop,&seq)==CB_WRITER_OUTCOME_UNKNOWN);
    cb_sim_fs_destroy(sim); return 0;
}
