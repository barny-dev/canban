#include "canban/store.h"
#include "sim_fs.h"
#include <yyjson.h>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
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
int main(void) { run(0); run(1); return 0; }
