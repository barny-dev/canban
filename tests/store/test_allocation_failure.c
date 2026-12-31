#include "canban/store.h"
#include "canban/journal.h"
#include "planner_internal.h"
#include "store_internal.h"
#include "snapshot_load.h"
#include "snapshot.h"
#include "sim_fs.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdlib.h>
#include <string.h>

/* These allocators are linked only into this test's writer and snapshot
 * loader objects. Their failures depend on the requested size, not globals. */
void *cb_test_frame_malloc(size_t size)
{ return size==4096 ? NULL : malloc(size); }
void *cb_test_snapshot_realloc(void *ptr,size_t size)
{ return size==4096 ? NULL : realloc(ptr,size); }
static cb_fs_status random_id(void *ctx,unsigned char *out,size_t n)
{ unsigned *seed=ctx; ++*seed; memset(out,(int)(*seed & 255),n); return CB_FS_OK; }
static cb_fs_status clock_now(void *ctx,char out[21])
{ (void)ctx; memcpy(out,"2026-12-27T00:00:00Z",21); return CB_FS_OK; }
static cb_fs_status monotonic(void *ctx,uint64_t *out)
{ (void)ctx; *out=0; return CB_FS_OK; }
#define SLICE(s) (cb_slice){s,sizeof(s)-1}
static void commit_allocation_failure(void)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    unsigned seed=0; cb_store_options opts={random_id,&seed,clock_now,NULL,monotonic,NULL}; cb_store *store=NULL;
    assert(cb_store_create(fs,&opts,&store)==CB_OK);
    cb_plan *plan=NULL; cb_slice desc=SLICE("x");
    assert(cb_plan_board_create(store->core,random_id,&seed,SLICE("CB"),SLICE("Board"),desc,&plan)==CB_PLAN_OK);
    assert(cb_plan_prepare(store->core,plan)==CB_PLAN_OK);
    size_t base=plan->size; cb_plan_destroy(plan); seed=0;
    assert(base<4096-CB_JOURNAL_RECORD_OVERHEAD);
    size_t desc_len=1+(4096-CB_JOURNAL_RECORD_OVERHEAD-base);
    char *text=malloc(desc_len); assert(text); memset(text,'x',desc_len);
    desc=(cb_slice){text,desc_len};
    assert(cb_plan_board_create(store->core,random_id,&seed,SLICE("CB"),SLICE("Board"),desc,&plan)==CB_PLAN_OK);
    assert(cb_plan_prepare(store->core,plan)==CB_PLAN_OK && plan->size+CB_JOURNAL_RECORD_OVERHEAD==4096);
    cb_plan_destroy(plan); seed=0;
    cb_command command={0}; cb_commit_result result;
    command.kind=CB_BOARD_CREATE; command.as.board_create.prefix=SLICE("CB");
    command.as.board_create.name=SLICE("Board"); command.as.board_create.description=desc;
    cb_sim_fs_fail_after(sim,0);
    assert(cb_store_execute(store,&command,&result)==CB_INTERNAL);
    assert(cb_sim_fs_calls(sim)==0 && store->core->writer.sequence==0 && !store->core->writer.poisoned);
    assert(cb_state_board_count(store->core->state)==0 && !result.changes_json && !result.primary_json);
    command.as.board_create.description.length--;
    assert(cb_store_execute(store,&command,&result)==CB_OK && result.sequence==1);
    cb_commit_result_free(&result); free(text);
    cb_store_abort(store->core); free(store); cb_sim_fs_destroy(sim);
}
static void snapshot_allocation_failure(void)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    const char *dir="boards/0123456789abcdef0123456789abcdef";
    const char *tmp="boards/0123456789abcdef0123456789abcdef/.canban-tmp-00000000000000000000000000000001";
    const char *file="boards/0123456789abcdef0123456789abcdef/board.json";
    const char *image="{}";
    assert(fs->mkdir(fs->ctx,"boards")==CB_FS_OK && fs->mkdir(fs->ctx,dir)==CB_FS_OK);
    assert(cb_snapshot_write(fs,dir,tmp,file,image,strlen(image))==CB_FS_OK);
    for (size_t i=0;i<80;++i) {
        cb_state *state=cb_state_create(); cb_owned_temps temps; assert(state);
        assert(cb_snapshot_load(fs,state,&temps)==CB_LOAD_NO_MEMORY);
        cb_owned_temps_free(&temps); cb_state_destroy(state);
    }
    cb_sim_fs_destroy(sim);
}
int main(void)
{ commit_allocation_failure(); snapshot_allocation_failure(); return 0; }
