#include "canban/store.h"
#include "sim_fs.h"
#include "../../src/store/store_internal.h"
#include <yyjson.h>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdlib.h>
#include <string.h>
typedef struct context { unsigned seed; uint64_t now; int fail_clock; } context;
static cb_fs_status random_id(void *ctx,unsigned char *out,size_t n)
{ context *c=ctx; ++c->seed; memset(out,(int)(c->seed & 255),n); return CB_FS_OK; }
static cb_fs_status clock_now(void *ctx,char out[21])
{ (void)ctx; memcpy(out,"2026-12-27T00:00:00Z",21); return CB_FS_OK; }
static cb_fs_status monotonic(void *ctx,uint64_t *out) { context *c=ctx; if (c->fail_clock) return CB_FS_IO; *out=c->now; return CB_FS_OK; }
#define SLICE(s) (cb_slice){s,sizeof(s)-1}
static uint64_t frontier(cb_fs *fs)
{
    cb_fs_handle h; char data[4096]; size_t n;
    assert(fs->open(fs->ctx,"database.json",CB_FS_READ,&h)==CB_FS_OK);
    assert(fs->read(fs->ctx,h,data,sizeof(data),&n)==CB_FS_OK && fs->close(fs->ctx,h)==CB_FS_OK);
    yyjson_doc *doc=yyjson_read(data,n,0); assert(doc);
    uint64_t value=yyjson_get_uint(yyjson_obj_get(yyjson_doc_get_root(doc),"checkpoint_sequence"));
    yyjson_doc_free(doc); return value;
}
static void run(int by_count)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    context ctx={0,0,0}; cb_store_options opts={random_id,&ctx,clock_now,NULL,monotonic,&ctx}; cb_store *store=NULL;
    assert(cb_store_create(fs,&opts,&store)==CB_OK);
    int present; uint64_t deadline;
    assert(cb_store_maintenance_deadline(store,&present,&deadline)==CB_OK && !present);
    cb_command command={0}; cb_commit_result result;
    command.kind=CB_BOARD_CREATE; command.as.board_create.prefix=SLICE("CB"); command.as.board_create.name=SLICE("Board"); command.as.board_create.description=SLICE("");
    assert(cb_store_execute(store,&command,&result)==CB_OK && result.maintenance_status==CB_OK);
    char board[33]; memcpy(board,result.primary_id,33); cb_commit_result_free(&result);
    assert(frontier(fs)==0);
    assert(cb_store_maintenance_deadline(store,&present,&deadline)==CB_OK && present && deadline==60);
    if (!by_count) {
        cb_slice changed=SLICE("Changed");
        ctx.now=30; memset(&command,0,sizeof(command)); command.kind=CB_BOARD_UPDATE;
        command.board_id=board; command.as.board_update.name=&changed;
        assert(cb_store_execute(store,&command,&result)==CB_OK && !result.no_op);
        cb_commit_result_free(&result);
        assert(cb_store_maintenance_deadline(store,&present,&deadline)==CB_OK && present && deadline==60);
        ctx.now=59; assert(cb_store_poll(store)==CB_OK && frontier(fs)==0);
        cb_sim_fs_fail_after(sim,1);
        ctx.now=60; assert(cb_store_poll(store)==CB_IO_ERROR);
        assert(cb_store_maintenance_deadline(store,&present,&deadline)==CB_OK && present && deadline==60);
        ctx.now=60; assert(cb_store_poll(store)==CB_OK && frontier(fs)==2);
        assert(cb_store_maintenance_deadline(store,&present,&deadline)==CB_OK && !present);
        ctx.now=120; assert(cb_store_poll(store)==CB_OK && frontier(fs)==2);
    } else {
        cb_slice a=SLICE("A"),b=SLICE("B");
        cb_slice original=SLICE("Board");
        memset(&command,0,sizeof(command)); command.kind=CB_BOARD_UPDATE; command.board_id=board;
        command.as.board_update.name=&original;
        for (size_t i=0;i<100;++i) {
            assert(cb_store_execute(store,&command,&result)==CB_OK && result.no_op);
            cb_commit_result_free(&result);
        }
        assert(frontier(fs)==0);
        for (size_t i=0;i<99;++i) {
            memset(&command,0,sizeof(command)); command.kind=CB_BOARD_UPDATE; command.board_id=board;
            command.as.board_update.name=(i%2)?&a:&b;
            if (i==98) ctx.fail_clock=1;
            assert(cb_store_execute(store,&command,&result)==CB_OK && result.maintenance_status==CB_OK);
            cb_commit_result_free(&result);
        }
        assert(frontier(fs)==100);
        ctx.fail_clock=0;
        assert(cb_store_maintenance_deadline(store,&present,&deadline)==CB_OK && !present);
    }
    /* A subsequent dirty close must materialize the latest transaction. */
    cb_slice close_name=SLICE("Before close");
    memset(&command,0,sizeof(command)); command.kind=CB_BOARD_UPDATE; command.board_id=board;
    command.as.board_update.name=&close_name;
    assert(cb_store_execute(store,&command,&result)==CB_OK && !result.no_op);
    uint64_t close_sequence=result.sequence; cb_commit_result_free(&result);
    assert(cb_store_close(store)==CB_OK && frontier(fs)==close_sequence); cb_sim_fs_destroy(sim);
}
static cb_fs_status (*real_unlink)(void *,const char *);
static cb_fs_status (*real_sync_dir)(void *,const char *);
static int fail_unlink,fail_sync,fail_root_sync;
static cb_fs_status injected_unlink(void *ctx,const char *path)
{
    if (fail_unlink && !strcmp(path,"journal/000000000001.log")) {
        fail_unlink=0; return CB_FS_IO;
    }
    return real_unlink(ctx,path);
}
static cb_fs_status injected_sync(void *ctx,const char *path)
{
    if (fail_root_sync && !strcmp(path,"")) { fail_root_sync=0; return CB_FS_IO; }
    if (fail_sync && !strcmp(path,"journal")) { fail_sync=0; return CB_FS_IO; }
    return real_sync_dir(ctx,path);
}
static void automatic_uncertain_manifest(void)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    context ctx={0,0,0}; cb_store_options opts={random_id,&ctx,clock_now,NULL,monotonic,&ctx}; cb_store *store=NULL;
    assert(cb_store_create(fs,&opts,&store)==CB_OK);
    cb_command command={0}; cb_commit_result result;
    command.kind=CB_BOARD_CREATE; command.as.board_create.prefix=SLICE("CB");
    command.as.board_create.name=SLICE("Board"); command.as.board_create.description=SLICE("");
    assert(cb_store_execute(store,&command,&result)==CB_OK);
    char board[33]; memcpy(board,result.primary_id,33); cb_commit_result_free(&result);
    store->dirty_transactions=99;
    cb_slice name=SLICE("Committed"); memset(&command,0,sizeof(command));
    command.kind=CB_BOARD_UPDATE; command.board_id=board; command.as.board_update.name=&name;
    real_sync_dir=fs->sync_dir; fs->sync_dir=injected_sync; fail_root_sync=1;
    assert(cb_store_execute(store,&command,&result)==CB_OK && result.sequence==2 && result.maintenance_status==CB_IO_ERROR);
    cb_commit_result_free(&result);
    cb_query q={0}; cb_query_result got; q.kind=CB_GET_BOARD; q.id=board;
    assert(cb_store_query(store,&q,&got)==CB_OK && got.sequence==2 && strstr(got.json,"Committed")); cb_query_result_free(&got);
    assert(cb_store_execute(store,&command,&result)==CB_IO_ERROR);
    assert(cb_store_close(store)==CB_IO_ERROR);
    fs->sync_dir=real_sync_dir; cb_sim_fs_crash(sim);
    assert(cb_store_open(fs,&opts,&store)==CB_OK);
    assert(cb_store_query(store,&q,&got)==CB_OK && got.sequence==2 && strstr(got.json,"Committed")); cb_query_result_free(&got);
    assert(cb_store_close(store)==CB_OK); cb_sim_fs_destroy(sim);
}
static void reclaim_retry(int sync_failure,int automatic)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    context ctx={0,0,0}; cb_store_options opts={random_id,&ctx,clock_now,NULL,monotonic,&ctx}; cb_store *store=NULL;
    assert(cb_store_create(fs,&opts,&store)==CB_OK);
    cb_command command={0}; cb_commit_result result;
    command.kind=CB_BOARD_CREATE; command.as.board_create.prefix=SLICE("CB");
    command.as.board_create.name=SLICE("Board"); command.as.board_create.description=SLICE("");
    assert(cb_store_execute(store,&command,&result)==CB_OK);
    char board[33]; memcpy(board,result.primary_id,33); cb_commit_result_free(&result);
    store->core->writer.size=16u*1024u*1024u;
    cb_slice name=SLICE("Next"); memset(&command,0,sizeof(command));
    command.kind=CB_BOARD_UPDATE; command.board_id=board; command.as.board_update.name=&name;
    assert(cb_store_execute(store,&command,&result)==CB_OK && result.sequence==2); cb_commit_result_free(&result);
    real_unlink=fs->unlink; real_sync_dir=fs->sync_dir; fs->unlink=injected_unlink; fs->sync_dir=injected_sync;
    fail_unlink=!sync_failure; fail_sync=sync_failure;
    uint64_t expected=2;
    if (automatic) {
        cb_slice later=SLICE("Durable"); command.as.board_update.name=&later;
        store->dirty_transactions=99;
        assert(cb_store_execute(store,&command,&result)==CB_OK && !result.no_op);
        assert(result.sequence==3 && result.maintenance_status==CB_IO_ERROR);
        cb_commit_result_free(&result); expected=3;
    } else assert(cb_store_checkpoint(store)==CB_IO_ERROR);
    assert(frontier(fs)==expected);
    int present; uint64_t deadline;
    assert(cb_store_maintenance_deadline(store,&present,&deadline)==CB_OK && present && deadline==0);
    if (sync_failure) {
        fail_sync=1;
        assert(cb_store_checkpoint(store)==CB_IO_ERROR);
        assert(cb_store_maintenance_deadline(store,&present,&deadline)==CB_OK && present && deadline==0);
    }
    assert(cb_store_poll(store)==CB_OK);
    assert(cb_store_maintenance_deadline(store,&present,&deadline)==CB_OK && !present);
    fs->unlink=real_unlink; fs->sync_dir=real_sync_dir;
    assert(cb_store_close(store)==CB_OK);
    cb_sim_fs_crash(sim);
    cb_fs_handle h; assert(fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ,&h)==CB_FS_NOT_FOUND);
    assert(fs->open(fs->ctx,"journal/000000000002.log",CB_FS_READ,&h)==CB_FS_OK);
    assert(fs->close(fs->ctx,h)==CB_FS_OK);
    assert(cb_store_open(fs,&opts,&store)==CB_OK);
    cb_query q={0}; cb_query_result got; q.kind=CB_GET_BOARD; q.id=board;
    assert(cb_store_query(store,&q,&got)==CB_OK && got.sequence==expected);
    if (automatic) assert(strstr(got.json,"Durable")!=NULL);
    cb_query_result_free(&got);
    assert(cb_store_close(store)==CB_OK); cb_sim_fs_destroy(sim);
}
static void recovery_and_clock(void)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    context ctx={0,10,0}; cb_store_options opts={random_id,&ctx,clock_now,NULL,monotonic,&ctx}; cb_store *store=NULL;
    assert(cb_store_create(fs,&opts,&store)==CB_OK);
    cb_command command={0}; cb_commit_result result;
    command.kind=CB_BOARD_CREATE; command.as.board_create.prefix=SLICE("CB");
    command.as.board_create.name=SLICE("Board"); command.as.board_create.description=SLICE("");
    assert(cb_store_execute(store,&command,&result)==CB_OK); cb_commit_result_free(&result);
    cb_store_abort(store->core); free(store); ctx.now=100;
    assert(cb_store_open(fs,&opts,&store)==CB_OK);
    int present; uint64_t deadline;
    assert(cb_store_maintenance_deadline(store,&present,&deadline)==CB_OK && present && deadline==160);
    ctx.now=159; assert(cb_store_poll(store)==CB_OK && frontier(fs)==0);
    ctx.now=160; assert(cb_store_poll(store)==CB_OK && frontier(fs)==1);
    ctx.now=UINT64_MAX-30;
    cb_slice name=SLICE("Overflow"); memset(&command,0,sizeof(command));
    command.kind=CB_BOARD_CREATE; command.as.board_create.prefix=SLICE("OV");
    command.as.board_create.name=name; command.as.board_create.description=SLICE("");
    assert(cb_store_execute(store,&command,&result)==CB_OK && result.maintenance_status==CB_OK);
    cb_commit_result_free(&result);
    assert(frontier(fs)==2);
    assert(cb_store_maintenance_deadline(store,&present,&deadline)==CB_OK && !present);
    assert(cb_store_close(store)==CB_OK); cb_sim_fs_destroy(sim);
}
int main(void) { run(0); run(1); reclaim_retry(0,0); reclaim_retry(1,0); reclaim_retry(0,1); recovery_and_clock(); automatic_uncertain_manifest(); return 0; }

