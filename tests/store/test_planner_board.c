#include "planner.h"
#include "sim_fs.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <string.h>
static cb_fs_status random_id(void *ctx,unsigned char *out,size_t n)
{ unsigned *x=ctx; ++*x; memset(out,(int)(*x & 255),n); return CB_FS_OK; }
#define SLICE(s) (cb_slice){s,sizeof(s)-1}
int main(void)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    unsigned seed=0; cb_store_core *s=NULL; assert(cb_store_create_core(fs,random_id,&seed,&s)==CB_OPEN_OK);
    cb_plan *plan=NULL,*stale=NULL; cb_plan_result result; uint64_t actual=0;
    assert(cb_plan_board_create(s,random_id,&seed,SLICE("CB"),SLICE("Board"),SLICE(""),&plan)==CB_PLAN_OK);
    assert(cb_state_board_count(s->state)==0);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK && result.sequence==1 && !result.no_op);
    char id[33]; memcpy(id,result.primary_id,33); cb_plan_destroy(plan);
    assert(cb_state_board_count(s->state)==1);
    assert(cb_plan_board_create(s,random_id,&seed,SLICE("cb"),SLICE("Other"),SLICE(""),&plan)==CB_PLAN_EXISTS && !plan);
    cb_slice renamed=SLICE("Renamed"); cb_expected_revision exp={1,2};
    assert(cb_plan_board_update(s,id,exp,&renamed,NULL,&plan,&actual)==CB_PLAN_CONFLICT && actual==1 && !plan);
    exp.value=1;
    assert(cb_plan_board_update(s,id,exp,NULL,NULL,&plan,&actual)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK && result.no_op && result.sequence==1);
    cb_plan_destroy(plan);
    assert(cb_plan_board_update(s,id,exp,&renamed,NULL,&stale,&actual)==CB_PLAN_OK);
    assert(cb_plan_board_update(s,id,exp,&renamed,NULL,&plan,&actual)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK && result.sequence==2); cb_plan_destroy(plan);
    assert(cb_plan_execute(s,stale,&result)==CB_PLAN_CONFLICT); cb_plan_destroy(stale);
    exp.value=2; assert(cb_plan_board_delete(s,id,exp,&plan,&actual)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK && result.sequence==3); cb_plan_destroy(plan);
    assert(cb_state_board_count(s->state)==0);
    cb_sim_fs_crash(sim); cb_store_abort(s); s=NULL;
    assert(cb_store_open_core(fs,&s)==CB_OPEN_OK && s->writer.sequence==3 && cb_state_board_count(s->state)==0);
    cb_store_abort(s); cb_sim_fs_destroy(sim); return 0;
}
