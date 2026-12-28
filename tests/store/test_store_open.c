#include "store_open.h"
#include "commit.h"
#include "sim_fs.h"
#include "snapshot.h"
#include <stdlib.h>
#include <yyjson.h>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <string.h>
static cb_fs_status random_id(void *ctx,unsigned char *out,size_t n)
{ (void)ctx; memset(out,1,n); return CB_FS_OK; }
static cb_fs_status (*real_flush)(void *,cb_fs_handle);
static cb_fs_status (*real_sync_dir)(void *,const char *);
static int fail_barrier,root_syncs;
static cb_fs_status barrier_flush(void *ctx,cb_fs_handle h)
{ if (fail_barrier==1) return CB_FS_IO; return real_flush(ctx,h); }
static cb_fs_status barrier_sync(void *ctx,const char *path)
{
    if (fail_barrier==4 && !strcmp(path,"") && ++root_syncs==3) return CB_FS_IO;
    if ((fail_barrier==2 && !strcmp(path,"journal")) || (fail_barrier==3 && !strcmp(path,""))) return CB_FS_IO;
    return real_sync_dir(ctx,path);
}
typedef struct replacement { cb_store_core *store; cb_state *candidate; } replacement;
static void publish(void *ctx,uint64_t seq)
{ replacement *r=ctx; (void)seq; cb_state_destroy(r->store->state); r->store->state=r->candidate; r->candidate=NULL; }
int main(void)
{
    const char *json="{\"changes\":[{\"type\":\"board\",\"action\":\"put\",\"board_id\":\"0123456789abcdef0123456789abcdef\",\"image\":{\"id\":\"0123456789abcdef0123456789abcdef\",\"prefix\":\"CB\",\"name\":\"Board\",\"description\":\"\",\"revision\":1,\"next_card_number\":1,\"columns\":[{\"id\":\"0123456789abcdef0123456789abcdee\",\"name\":\"Backlog\"}],\"labels\":[]}}]}";
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    cb_store_core *store=NULL,*other=NULL;
    assert(cb_store_create_core(fs,random_id,NULL,&store)==CB_OPEN_OK);
    assert(cb_store_open_core(fs,&other)==CB_OPEN_BUSY && !other);
    cb_state *candidate=cb_state_create(); assert(candidate);
    assert(cb_state_apply_json(candidate,json,strlen(json))==CB_STATE_VALID && cb_state_validate_all(candidate)==CB_STATE_VALID);
    replacement r={store,candidate}; cb_prepared_commit plan={json,strlen(json),0,publish,&r}; uint64_t seq;
    assert(cb_commit_prepared(&store->writer,&plan,&seq)==CB_WRITER_OK && seq==1 && !r.candidate);
    assert(cb_state_board_count(store->state)==1);
    const char *json2="{\"changes\":[{\"type\":\"board\",\"action\":\"put\",\"board_id\":\"0123456789abcdef0123456789abcdef\",\"image\":{\"id\":\"0123456789abcdef0123456789abcdef\",\"prefix\":\"CB\",\"name\":\"Updated\",\"description\":\"\",\"revision\":2,\"next_card_number\":1,\"columns\":[{\"id\":\"0123456789abcdef0123456789abcdee\",\"name\":\"Backlog\"}],\"labels\":[]}}]}";
    candidate=cb_state_clone(store->state); assert(candidate);
    assert(cb_state_apply_json(candidate,json2,strlen(json2))==CB_STATE_VALID && cb_state_validate_all(candidate)==CB_STATE_VALID);
    r.candidate=candidate; plan.payload=json2; plan.payload_size=strlen(json2);
    assert(cb_commit_prepared(&store->writer,&plan,&seq)==CB_WRITER_OK && seq==2);
    /* Simulate a snapshot ahead of the checkpoint when a crash interrupts it. */
    const char *dir="boards/0123456789abcdef0123456789abcdef";
    assert(fs->mkdir(fs->ctx,dir)==CB_FS_OK && fs->sync_dir(fs->ctx,"boards")==CB_FS_OK);
    size_t image_size; char *image=yyjson_val_write(cb_state_board_at(store->state,0),0,&image_size); assert(image);
    assert(cb_snapshot_write(fs,dir,"boards/0123456789abcdef0123456789abcdef/.canban-tmp-00000000000000000000000000000001", "boards/0123456789abcdef0123456789abcdef/board.json",image,image_size)==CB_FS_OK);
    free(image);
    cb_sim_fs_crash(sim); cb_store_abort(store); store=NULL;
    assert(cb_store_open_core(fs,&store)==CB_OPEN_OK);
    assert(store->writer.sequence==2 && cb_state_board_count(store->state)==1);
    assert(!strcmp(yyjson_get_str(yyjson_obj_get(cb_state_board_at(store->state,0),"name")),"Updated"));
    cb_store_abort(store); store=NULL;
    real_flush=fs->flush; real_sync_dir=fs->sync_dir; fs->flush=barrier_flush; fs->sync_dir=barrier_sync;
    for (int step=1;step<=3;++step) {
        fail_barrier=step;
        assert(cb_store_open_core(fs,&store)==CB_OPEN_IO && !store);
        fail_barrier=0;
        assert(cb_store_open_core(fs,&store)==CB_OPEN_OK);
        cb_store_abort(store); store=NULL;
    }
    /* A visible segment created before a failed directory sync survives a
     * process-only restart; the reopen barrier must persist its name. */
    assert(cb_store_open_core(fs,&store)==CB_OPEN_OK);
    store->writer.size=16u*1024u*1024u+1u;
    r.store=store; r.candidate=cb_state_clone(store->state); assert(r.candidate);
    fail_barrier=2;
    assert(cb_commit_prepared(&store->writer,&plan,&seq)==CB_WRITER_OUTCOME_UNKNOWN);
    fail_barrier=0; cb_state_destroy(r.candidate); r.candidate=NULL; cb_store_abort(store); store=NULL;
    assert(cb_store_open_core(fs,&store)==CB_OPEN_OK);
    r.store=store; r.candidate=cb_state_clone(store->state); assert(r.candidate);
    assert(cb_commit_prepared(&store->writer,&plan,&seq)==CB_WRITER_OK && seq==3);
    cb_store_abort(store); store=NULL; cb_sim_fs_crash(sim);
    assert(cb_store_open_core(fs,&store)==CB_OPEN_OK && store->writer.sequence==3);
    /* Flush failure leaves a complete visible transaction; reopen persists it
     * before an immediately following rotation can acknowledge another. */
    r.store=store; r.candidate=cb_state_clone(store->state); assert(r.candidate);
    fail_barrier=1;
    assert(cb_commit_prepared(&store->writer,&plan,&seq)==CB_WRITER_OUTCOME_UNKNOWN);
    fail_barrier=0; cb_state_destroy(r.candidate); r.candidate=NULL; cb_store_abort(store); store=NULL;
    assert(cb_store_open_core(fs,&store)==CB_OPEN_OK && store->writer.sequence==4);
    store->writer.size=16u*1024u*1024u+1u;
    r.store=store; r.candidate=cb_state_clone(store->state); assert(r.candidate);
    assert(cb_commit_prepared(&store->writer,&plan,&seq)==CB_WRITER_OK && seq==5);
    cb_store_abort(store); store=NULL; cb_sim_fs_crash(sim);
    assert(cb_store_open_core(fs,&store)==CB_OPEN_OK && store->writer.sequence==5);
    cb_store_abort(store);
    fs->flush=real_flush; fs->sync_dir=real_sync_dir;
    cb_sim_fs_destroy(sim);
    /* The initial manifest is visible despite its final root sync failing. */
    sim=cb_sim_fs_create(); assert(sim); fs=cb_sim_fs_interface(sim);
    real_flush=fs->flush; real_sync_dir=fs->sync_dir; fs->sync_dir=barrier_sync;
    root_syncs=0; fail_barrier=4; store=NULL;
    assert(cb_store_create_core(fs,random_id,NULL,&store)==CB_OPEN_IO && !store);
    fail_barrier=0; assert(cb_store_open_core(fs,&store)==CB_OPEN_OK);
    r.store=store; r.candidate=cb_state_create(); assert(r.candidate);
    assert(cb_state_apply_json(r.candidate,json,strlen(json))==CB_STATE_VALID && cb_state_validate_all(r.candidate)==CB_STATE_VALID);
    plan.payload=json; plan.payload_size=strlen(json);
    assert(cb_commit_prepared(&store->writer,&plan,&seq)==CB_WRITER_OK && seq==1);
    cb_store_abort(store); store=NULL; cb_sim_fs_crash(sim);
    assert(cb_store_open_core(fs,&store)==CB_OPEN_OK && store->writer.sequence==1);
    cb_store_abort(store); fs->sync_dir=real_sync_dir; cb_sim_fs_destroy(sim); return 0;
}
