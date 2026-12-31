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
static int fail_random;
static cb_fs_status random_id(void *ctx,unsigned char *out,size_t n)
{ context *c=ctx; if (fail_random) return CB_FS_IO; ++c->seed; memset(out,(int)(c->seed & 255),n); return CB_FS_OK; }
static cb_fs_status clock_now(void *ctx,char out[21])
{ (void)ctx; memcpy(out,"2026-12-27T00:00:00Z",21); return CB_FS_OK; }
static cb_fs_status monotonic(void *ctx,uint64_t *out) { context *c=ctx; if (c->fail_clock) { if (c->fail_clock==2) fail_random=1; return CB_FS_IO; } *out=c->now; return CB_FS_OK; }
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
            if (i==97) assert(store->dirty_transactions==99 && frontier(fs)==0);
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
static void recovered_threshold(void)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    context ctx={0,0,0}; cb_store_options opts={random_id,&ctx,clock_now,NULL,monotonic,&ctx}; cb_store *store=NULL;
    cb_command command={0}; cb_commit_result result;
    assert(cb_store_create(fs,&opts,&store)==CB_OK);
    command.kind=CB_BOARD_CREATE; command.as.board_create.prefix=SLICE("CB"); command.as.board_create.name=SLICE("First"); command.as.board_create.description=SLICE("");
    assert(cb_store_execute(store,&command,&result)==CB_OK); char board[33]; memcpy(board,result.primary_id,33); cb_commit_result_free(&result);
    cb_slice names[]={SLICE("A"),SLICE("B")}; memset(&command,0,sizeof(command));
    command.kind=CB_BOARD_UPDATE; command.board_id=board;
    for (size_t i=0;i<99;++i) {
        command.as.board_update.name=&names[i%2]; if (i==98) fail_random=1;
        assert(cb_store_execute(store,&command,&result)==CB_OK && result.sequence==i+2);
        assert(result.maintenance_status==(i==98?CB_IO_ERROR:CB_OK)); cb_commit_result_free(&result);
    }
    assert(store->dirty_transactions==100 && frontier(fs)==0 && cb_store_health(store)==CB_OK);
    fail_random=0; cb_store_abort(store->core); free(store); cb_sim_fs_crash(sim);
    assert(cb_store_open(fs,&opts,&store)==CB_OK && store->dirty_transactions==100);
    int present; uint64_t deadline;
    assert(cb_store_maintenance_deadline(store,&present,&deadline)==CB_OK && present && deadline==0);
    assert(cb_store_poll(store)==CB_OK && frontier(fs)==100 && store->dirty_transactions==0);
    assert(cb_store_close(store)==CB_OK); cb_sim_fs_destroy(sim);
}
static cb_fs_status (*real_unlink)(void *,const char *);
static cb_fs_status (*real_sync_dir)(void *,const char *);
static cb_fs_status (*real_close)(void *,cb_fs_handle);
static cb_fs_status (*real_unlock)(void *,cb_fs_handle);
static cb_fs_handle close_target;
static int fail_close_target,fail_unlock_target;
static cb_fs_status injected_close(void *ctx,cb_fs_handle h)
{
    cb_fs_status status=real_close(ctx,h);
    if (fail_close_target && h==close_target) { fail_close_target=0; return CB_FS_IO; }
    return status;
}
static cb_fs_status injected_unlock(void *ctx,cb_fs_handle h)
{
    cb_fs_status status=real_unlock(ctx,h);
    if (fail_unlock_target) { fail_unlock_target=0; return CB_FS_IO; }
    return status;
}
static int fail_unlink,fail_sync,fail_root_sync;
static int fail_second,trace_maintenance,unexpected_maintenance;
static cb_fs_status (*real_write)(void *,cb_fs_handle,const void *,size_t,size_t *);
static cb_fs_status (*real_replace)(void *,const char *,const char *);
static cb_fs_status traced_write(void *ctx,cb_fs_handle h,const void *data,size_t n,size_t *written)
{ if (trace_maintenance) ++unexpected_maintenance; return real_write(ctx,h,data,n,written); }
static cb_fs_status traced_replace(void *ctx,const char *from,const char *to)
{ if (trace_maintenance) ++unexpected_maintenance; return real_replace(ctx,from,to); }
static cb_fs_status injected_unlink(void *ctx,const char *path)
{
    if (fail_unlink && !strcmp(path,"journal/000000000001.log")) {
        fail_unlink=0; return CB_FS_IO;
    }
    if (fail_second && !strcmp(path,"journal/000000000002.log")) {
        --fail_second; return CB_FS_IO;
    }
    return real_unlink(ctx,path);
}
static cb_fs_status injected_sync(void *ctx,const char *path)
{
    if (trace_maintenance && strcmp(path,"journal")) ++unexpected_maintenance;
    if (fail_root_sync && !strcmp(path,"")) { fail_root_sync=0; return CB_FS_IO; }
    if (fail_sync && !strcmp(path,"journal")) { fail_sync=0; return CB_FS_IO; }
    return real_sync_dir(ctx,path);
}
static void multi_segment_retry(void)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    context ctx={0,10,0}; cb_store_options opts={random_id,&ctx,clock_now,NULL,monotonic,&ctx}; cb_store *store=NULL;
    cb_command command={0}; cb_commit_result result;
    assert(cb_store_create(fs,&opts,&store)==CB_OK);
    command.kind=CB_BOARD_CREATE; command.as.board_create.prefix=SLICE("CB"); command.as.board_create.name=SLICE("One"); command.as.board_create.description=SLICE("");
    assert(cb_store_execute(store,&command,&result)==CB_OK); char board[33]; memcpy(board,result.primary_id,33); cb_commit_result_free(&result);
    cb_slice names[]={SLICE("Two"),SLICE("Three"),SLICE("Four"),SLICE("Five")};
    memset(&command,0,sizeof(command)); command.kind=CB_BOARD_UPDATE; command.board_id=board;
    for (size_t i=0;i<2;++i) {
        store->core->writer.size=16u*1024u*1024u; command.as.board_update.name=&names[i];
        assert(cb_store_execute(store,&command,&result)==CB_OK && result.sequence==i+2); cb_commit_result_free(&result);
    }
    real_unlink=fs->unlink; real_sync_dir=fs->sync_dir; real_write=fs->write; real_replace=fs->replace;
    fs->unlink=injected_unlink; fs->sync_dir=injected_sync; fs->write=traced_write; fs->replace=traced_replace;
    fail_second=5; assert(cb_store_checkpoint(store)==CB_IO_ERROR && frontier(fs)==3);
    assert(fail_second==4 && cb_store_health(store)==CB_OK);
    for (size_t i=2;i<4;++i) {
        store->core->writer.size=16u*1024u*1024u; command.as.board_update.name=&names[i];
        assert(cb_store_execute(store,&command,&result)==CB_OK && result.sequence==i+2 && result.maintenance_status==CB_IO_ERROR); cb_commit_result_free(&result);
    }
    assert(fail_second==2 && store->dirty_transactions==2);
    int present; uint64_t deadline; assert(cb_store_maintenance_deadline(store,&present,&deadline)==CB_OK && present && deadline==0);
    trace_maintenance=1; unexpected_maintenance=0;
    assert(cb_store_poll(store)==CB_IO_ERROR && fail_second==1);
    assert(cb_store_poll(store)==CB_IO_ERROR && fail_second==0);
    fail_sync=1; assert(cb_store_poll(store)==CB_IO_ERROR && !fail_sync);
    assert(cb_store_poll(store)==CB_OK && unexpected_maintenance==0);
    trace_maintenance=0;
    assert(store->dirty_transactions==2 && frontier(fs)==3);
    assert(cb_store_maintenance_deadline(store,&present,&deadline)==CB_OK && present && deadline==70);
    cb_query q={0}; cb_query_result before,after; q.kind=CB_GET_BOARD; q.id=board;
    assert(cb_store_query(store,&q,&before)==CB_OK && before.sequence==5);
    fs->unlink=real_unlink; fs->sync_dir=real_sync_dir; fs->write=real_write; fs->replace=real_replace;
    cb_store_abort(store->core); free(store); cb_sim_fs_crash(sim);
    cb_fs_handle h;
    assert(fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ,&h)==CB_FS_NOT_FOUND);
    assert(fs->open(fs->ctx,"journal/000000000002.log",CB_FS_READ,&h)==CB_FS_NOT_FOUND);
    assert(fs->open(fs->ctx,"journal/000000000003.log",CB_FS_READ,&h)==CB_FS_NOT_FOUND);
    assert(fs->open(fs->ctx,"journal/000000000004.log",CB_FS_READ,&h)==CB_FS_OK && fs->close(fs->ctx,h)==CB_FS_OK);
    assert(fs->open(fs->ctx,"journal/000000000005.log",CB_FS_READ,&h)==CB_FS_OK && fs->close(fs->ctx,h)==CB_FS_OK);
    assert(cb_store_open(fs,&opts,&store)==CB_OK);
    assert(cb_store_query(store,&q,&after)==CB_OK && after.sequence==before.sequence && after.length==before.length && !memcmp(after.json,before.json,before.length));
    cb_query_result_free(&before); cb_query_result_free(&after);
    cb_slice last=SLICE("Six"); command.as.board_update.name=&last; store->core->writer.size=16u*1024u*1024u;
    assert(cb_store_execute(store,&command,&result)==CB_OK && result.sequence==6); cb_commit_result_free(&result);
    assert(cb_store_query(store,&q,&before)==CB_OK);
    cb_store_abort(store->core); free(store); cb_sim_fs_crash(sim);
    assert(cb_store_open(fs,&opts,&store)==CB_OK);
    assert(cb_store_query(store,&q,&after)==CB_OK && after.sequence==6 && after.length==before.length && !memcmp(after.json,before.json,before.length));
    cb_query_result_free(&before); cb_query_result_free(&after);
    assert(cb_store_close(store)==CB_OK); cb_sim_fs_destroy(sim);
}
static void checkpoint_priority(int clock_failure)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    context ctx={0,10,0}; cb_store_options opts={random_id,&ctx,clock_now,NULL,monotonic,&ctx}; cb_store *store=NULL;
    cb_command command={0}; cb_commit_result result;
    assert(cb_store_create(fs,&opts,&store)==CB_OK);
    command.kind=CB_BOARD_CREATE; command.as.board_create.prefix=SLICE("CB"); command.as.board_create.name=SLICE("One"); command.as.board_create.description=SLICE("");
    assert(cb_store_execute(store,&command,&result)==CB_OK); char board[33]; memcpy(board,result.primary_id,33); cb_commit_result_free(&result);
    cb_slice names[]={SLICE("Two"),SLICE("Three")}; memset(&command,0,sizeof(command));
    command.kind=CB_BOARD_UPDATE; command.board_id=board; command.as.board_update.name=&names[0];
    store->core->writer.size=16u*1024u*1024u;
    assert(cb_store_execute(store,&command,&result)==CB_OK && result.sequence==2); cb_commit_result_free(&result);
    real_unlink=fs->unlink; fs->unlink=injected_unlink; fail_unlink=1;
    assert(cb_store_checkpoint(store)==CB_IO_ERROR && !fail_unlink && frontier(fs)==2);
    fail_unlink=1; command.as.board_update.name=&names[1];
    assert(cb_store_execute(store,&command,&result)==CB_OK && result.sequence==3 && result.maintenance_status==CB_IO_ERROR && !fail_unlink); cb_commit_result_free(&result);
    ctx.now=70; ctx.fail_clock=clock_failure;
    assert(cb_store_poll(store)==CB_OK && frontier(fs)==3);
    assert(!store->dirty_transactions && !store->reclaim_pending);
    fs->unlink=real_unlink;
    assert(cb_store_close(store)==CB_OK); cb_sim_fs_destroy(sim);
}
static void close_pending(void)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    context ctx={0,0,0}; cb_store_options opts={random_id,&ctx,clock_now,NULL,monotonic,&ctx}; cb_store *store=NULL;
    cb_command command={0}; cb_commit_result result;
    assert(cb_store_create(fs,&opts,&store)==CB_OK);
    command.kind=CB_BOARD_CREATE; command.as.board_create.prefix=SLICE("CB"); command.as.board_create.name=SLICE("One"); command.as.board_create.description=SLICE("");
    assert(cb_store_execute(store,&command,&result)==CB_OK); char board[33]; memcpy(board,result.primary_id,33); cb_commit_result_free(&result);
    cb_slice next=SLICE("Two"); memset(&command,0,sizeof(command)); command.kind=CB_BOARD_UPDATE; command.board_id=board; command.as.board_update.name=&next;
    store->core->writer.size=16u*1024u*1024u;
    assert(cb_store_execute(store,&command,&result)==CB_OK && result.sequence==2); cb_commit_result_free(&result);
    real_unlink=fs->unlink; fs->unlink=injected_unlink; fail_unlink=1;
    assert(cb_store_checkpoint(store)==CB_IO_ERROR && !fail_unlink);
    fail_unlink=1; assert(cb_store_close(store)==CB_IO_ERROR && !fail_unlink);
    fs->unlink=real_unlink;
    assert(cb_store_open(fs,&opts,&store)==CB_OK);
    int present; uint64_t deadline;
    assert(cb_store_maintenance_deadline(store,&present,&deadline)==CB_OK && present && deadline==0);
    assert(cb_store_poll(store)==CB_OK);
    cb_query q={0}; cb_query_result got; q.kind=CB_GET_BOARD; q.id=board;
    assert(cb_store_query(store,&q,&got)==CB_OK && got.sequence==2 && strstr(got.json,"Two")); cb_query_result_free(&got);
    assert(cb_store_close(store)==CB_OK); cb_sim_fs_destroy(sim);
}
static void automatic_uncertain_manifest(int power_crash)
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
    assert(!fail_root_sync && result.primary_json && result.changes_json && !result.no_op);
    assert(result.actual_revision==1 && !strcmp(result.primary_id,board));
    assert(cb_store_health(store)==CB_REOPEN_REQUIRED);
    int present=1; uint64_t deadline=1;
    assert(cb_store_maintenance_deadline(store,&present,&deadline)==CB_REOPEN_REQUIRED && !present && !deadline);
    cb_query q={0}; cb_query_result got,before; q.kind=CB_GET_BOARD; q.id=board;
    assert(cb_store_query(store,&q,&before)==CB_OK && before.sequence==2 && strstr(before.json,"Committed"));
    assert(result.primary_length==before.length && !memcmp(result.primary_json,before.json,before.length));
    yyjson_doc *changes=yyjson_read(result.changes_json,result.changes_length,0); assert(changes);
    yyjson_val *array=yyjson_obj_get(yyjson_doc_get_root(changes),"changes");
    assert(yyjson_arr_size(array)==1);
    yyjson_val *effect=yyjson_arr_get(array,0);
    assert(yyjson_equals_str(yyjson_obj_get(effect,"type"),"board") && yyjson_equals_str(yyjson_obj_get(effect,"action"),"put"));
    assert(yyjson_equals_str(yyjson_obj_get(effect,"board_id"),board));
    yyjson_doc *primary=yyjson_read(result.primary_json,result.primary_length,0); assert(primary);
    assert(yyjson_equals(yyjson_obj_get(effect,"image"),yyjson_doc_get_root(primary)));
    yyjson_doc_free(primary); yyjson_doc_free(changes); cb_commit_result_free(&result);
    cb_slice next=SLICE("Continue"); command.as.board_update.name=&next;
    assert(cb_store_execute(store,&command,&result)==CB_IO_ERROR);
    assert(cb_store_close(store)==CB_IO_ERROR);
    fs->sync_dir=real_sync_dir; if (power_crash) cb_sim_fs_crash(sim);
    assert(cb_store_open(fs,&opts,&store)==CB_OK);
    assert(cb_store_health(store)==CB_OK);
    assert(cb_store_query(store,&q,&got)==CB_OK && got.sequence==2 && got.length==before.length && !memcmp(got.json,before.json,got.length)); cb_query_result_free(&got); cb_query_result_free(&before);
    assert(cb_store_execute(store,&command,&result)==CB_OK && result.sequence==3); cb_commit_result_free(&result);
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
    assert(cb_store_health(store)==CB_OK);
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
static void recovery_reclaim(int sync_failure)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    context ctx={0,100,0}; cb_store_options opts={random_id,&ctx,clock_now,NULL,monotonic,&ctx}; cb_store *store=NULL;
    cb_command command={0}; cb_commit_result result;
    assert(cb_store_create(fs,&opts,&store)==CB_OK);
    command.kind=CB_BOARD_CREATE; command.as.board_create.prefix=SLICE("CB");
    command.as.board_create.name=SLICE("First"); command.as.board_create.description=SLICE("");
    assert(cb_store_execute(store,&command,&result)==CB_OK && result.sequence==1);
    char board[33]; memcpy(board,result.primary_id,33); cb_commit_result_free(&result);
    store->core->writer.size=16u*1024u*1024u;
    cb_slice name=SLICE("Second"); memset(&command,0,sizeof(command));
    command.kind=CB_BOARD_UPDATE; command.board_id=board; command.as.board_update.name=&name;
    assert(cb_store_execute(store,&command,&result)==CB_OK && result.sequence==2); cb_commit_result_free(&result);
    real_unlink=fs->unlink; real_sync_dir=fs->sync_dir; fs->unlink=injected_unlink; fs->sync_dir=injected_sync;
    fail_unlink=!sync_failure; fail_sync=sync_failure;
    assert(cb_store_checkpoint(store)==CB_IO_ERROR && !fail_unlink && !fail_sync);
    assert(frontier(fs)==2);
    fs->unlink=real_unlink; fs->sync_dir=real_sync_dir;
    cb_store_abort(store->core); free(store);
    if (sync_failure==1) cb_sim_fs_crash(sim);
    assert(cb_store_open(fs,&opts,&store)==CB_OK);
    int present=0; uint64_t deadline=9;
    assert(cb_store_maintenance_deadline(store,&present,&deadline)==CB_OK);
    if (sync_failure==2) assert(!present); else assert(present && deadline==0);
    cb_query q={0}; cb_query_result got; q.kind=CB_GET_BOARD; q.id=board;
    assert(cb_store_query(store,&q,&got)==CB_OK && got.sequence==2 && strstr(got.json,"Second")); cb_query_result_free(&got);
    assert(cb_store_poll(store)==CB_OK);
    assert(cb_store_maintenance_deadline(store,&present,&deadline)==CB_OK && !present);
    cb_store_abort(store->core); free(store); cb_sim_fs_crash(sim);
    cb_fs_handle h;
    assert(fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ,&h)==CB_FS_NOT_FOUND);
    assert(fs->open(fs->ctx,"journal/000000000002.log",CB_FS_READ,&h)==CB_FS_OK && fs->close(fs->ctx,h)==CB_FS_OK);
    assert(cb_store_open(fs,&opts,&store)==CB_OK);
    assert(cb_store_maintenance_deadline(store,&present,&deadline)==CB_OK && !present);
    assert(cb_store_query(store,&q,&got)==CB_OK && got.sequence==2 && strstr(got.json,"Second")); cb_query_result_free(&got);
    name=SLICE("Third"); store->core->writer.size=16u*1024u*1024u;
    assert(cb_store_execute(store,&command,&result)==CB_OK && result.sequence==3); cb_commit_result_free(&result);
    cb_store_abort(store->core); free(store); cb_sim_fs_crash(sim);
    assert(cb_store_open(fs,&opts,&store)==CB_OK);
    assert(cb_store_query(store,&q,&got)==CB_OK && got.sequence==3 && strstr(got.json,"Third")); cb_query_result_free(&got);
    assert(cb_store_close(store)==CB_OK); cb_sim_fs_destroy(sim);
}
static void clock_anomalies(void)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    context ctx={0,100,0}; cb_store_options opts={random_id,&ctx,clock_now,NULL,monotonic,&ctx}; cb_store *store=NULL;
    cb_command command={0}; cb_commit_result result; int present; uint64_t deadline;
    assert(cb_store_create(fs,&opts,&store)==CB_OK);
    command.kind=CB_BOARD_CREATE; command.as.board_create.prefix=SLICE("CB"); command.as.board_create.name=SLICE("One"); command.as.board_create.description=SLICE("");
    assert(cb_store_execute(store,&command,&result)==CB_OK && result.sequence==1); cb_commit_result_free(&result);
    ctx.now=150; assert(cb_store_poll(store)==CB_OK && frontier(fs)==0);
    ctx.now=130; cb_sim_fs_fail_after(sim,1);
    assert(cb_store_poll(store)==CB_IO_ERROR && !cb_sim_fs_fault_pending(sim));
    int observed=0; assert(cb_store_take_clock_anomaly(store,&observed)==CB_OK && observed);
    assert(cb_store_take_clock_anomaly(store,&observed)==CB_OK && !observed);
    assert(cb_store_maintenance_deadline(store,&present,&deadline)==CB_OK && present && deadline==0);
    ctx.fail_clock=1; assert(cb_store_poll(store)==CB_OK && frontier(fs)==1);
    command.as.board_create.prefix=SLICE("CD"); command.as.board_create.name=SLICE("Two");
    cb_sim_fs_fail_after(sim,1);
    /* Fault is not used until after the journal commit, so inject it by
     * failing the first pre-I/O maintenance operation separately below. */
    cb_sim_fs_fail_after(sim,0);
    assert(cb_store_execute(store,&command,&result)==CB_OK && result.sequence==2 && result.maintenance_status==CB_OK);
    cb_commit_result_free(&result); assert(frontier(fs)==2);
    ctx.fail_clock=0; ctx.now=200; command.as.board_create.prefix=SLICE("CE");
    assert(cb_store_execute(store,&command,&result)==CB_OK && result.sequence==3); cb_commit_result_free(&result);
    ctx.fail_clock=1; assert(cb_store_poll(store)==CB_OK && frontier(fs)==3);
    ctx.fail_clock=0; ctx.now=300; command.as.board_create.prefix=SLICE("CF");
    assert(cb_store_execute(store,&command,&result)==CB_OK && result.sequence==4); cb_commit_result_free(&result);
    ctx.now=299; assert(cb_store_poll(store)==CB_OK && frontier(fs)==4);
    assert(cb_store_close(store)==CB_OK); cb_sim_fs_destroy(sim);
}
static void initial_clock_failure(void)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    context ctx={0,0,2}; cb_store_options opts={random_id,&ctx,clock_now,NULL,monotonic,&ctx}; cb_store *store=NULL;
    cb_command command={0}; cb_commit_result result;
    assert(cb_store_create(fs,&opts,&store)==CB_OK);
    command.kind=CB_BOARD_CREATE; command.as.board_create.prefix=SLICE("CB"); command.as.board_create.name=SLICE("One"); command.as.board_create.description=SLICE("");
    assert(cb_store_execute(store,&command,&result)==CB_OK && result.sequence==1 && result.maintenance_status==CB_IO_ERROR);
    int observed=0; assert(cb_store_take_clock_anomaly(store,&observed)==CB_OK && observed);
    cb_commit_result_free(&result); assert(fail_random && frontier(fs)==0 && cb_store_health(store)==CB_OK);
    int present; uint64_t deadline;
    assert(cb_store_maintenance_deadline(store,&present,&deadline)==CB_OK && present && deadline==0);
    fail_random=0; ctx.fail_clock=1;
    assert(cb_store_poll(store)==CB_OK && frontier(fs)==1);
    assert(cb_store_close(store)==CB_OK); cb_sim_fs_destroy(sim);
}
static void close_failures(int unlock_failure)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    context ctx={0,0,0}; cb_store_options opts={random_id,&ctx,clock_now,NULL,monotonic,&ctx}; cb_store *store=NULL;
    cb_command command={0}; cb_commit_result result;
    assert(cb_store_create(fs,&opts,&store)==CB_OK);
    command.kind=CB_BOARD_CREATE; command.as.board_create.prefix=SLICE("CB"); command.as.board_create.name=SLICE("Saved"); command.as.board_create.description=SLICE("");
    assert(cb_store_execute(store,&command,&result)==CB_OK); char board[33]; memcpy(board,result.primary_id,33); cb_commit_result_free(&result);
    assert(cb_store_checkpoint(store)==CB_OK);
    close_target=store->core->writer.file; real_close=fs->close; real_unlock=fs->unlock;
    fs->close=injected_close; fs->unlock=injected_unlock;
    fail_close_target=!unlock_failure; fail_unlock_target=unlock_failure;
    assert(cb_store_close(store)==CB_IO_ERROR && !fail_close_target && !fail_unlock_target);
    fs->close=real_close; fs->unlock=real_unlock;
    assert(cb_store_open(fs,&opts,&store)==CB_OK);
    cb_query q={0}; cb_query_result got; q.kind=CB_GET_BOARD; q.id=board;
    assert(cb_store_query(store,&q,&got)==CB_OK && got.sequence==1 && strstr(got.json,"Saved")); cb_query_result_free(&got);
    assert(cb_store_close(store)==CB_OK); cb_sim_fs_destroy(sim);
}
static void rotation_close_failure(void)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    context ctx={0,0,0}; cb_store_options opts={random_id,&ctx,clock_now,NULL,monotonic,&ctx}; cb_store *store=NULL;
    cb_command command={0}; cb_commit_result result;
    assert(cb_store_create(fs,&opts,&store)==CB_OK);
    command.kind=CB_BOARD_CREATE; command.as.board_create.prefix=SLICE("CB"); command.as.board_create.name=SLICE("Saved"); command.as.board_create.description=SLICE("");
    assert(cb_store_execute(store,&command,&result)==CB_OK); char board[33]; memcpy(board,result.primary_id,33); cb_commit_result_free(&result);
    assert(cb_store_checkpoint(store)==CB_OK && !store->dirty_transactions);
    close_target=store->core->writer.file; real_close=fs->close; fs->close=injected_close; fail_close_target=1;
    store->core->writer.size=16u*1024u*1024u;
    cb_slice name=SLICE("Pending"); memset(&command,0,sizeof(command)); command.kind=CB_BOARD_UPDATE;
    command.board_id=board; command.as.board_update.name=&name;
    assert(cb_store_execute(store,&command,&result)==CB_OUTCOME_UNKNOWN && !fail_close_target);
    assert(cb_store_health(store)==CB_REOPEN_REQUIRED);
    assert(cb_store_execute(store,&command,&result)==CB_OUTCOME_UNKNOWN);
    assert(cb_store_close(store)==CB_OUTCOME_UNKNOWN);
    fs->close=real_close;
    assert(cb_store_open(fs,&opts,&store)==CB_OK);
    cb_query q={0}; cb_query_result got; q.kind=CB_GET_BOARD; q.id=board;
    assert(cb_store_query(store,&q,&got)==CB_OK && got.sequence==1 && strstr(got.json,"Saved")); cb_query_result_free(&got);
    assert(cb_store_execute(store,&command,&result)==CB_OK && result.sequence==2); cb_commit_result_free(&result);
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
int main(void) { run(0); run(1); reclaim_retry(0,0); reclaim_retry(1,0); reclaim_retry(0,1); multi_segment_retry(); checkpoint_priority(0); checkpoint_priority(1); close_pending(); recovery_reclaim(0); recovery_reclaim(1); recovery_reclaim(2); clock_anomalies(); initial_clock_failure(); recovered_threshold(); close_failures(0); close_failures(1); rotation_close_failure(); recovery_and_clock(); automatic_uncertain_manifest(0); automatic_uncertain_manifest(1); return 0; }

