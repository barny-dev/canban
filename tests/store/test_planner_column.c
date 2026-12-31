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
    cb_plan *plan=NULL; cb_plan_result result; uint64_t actual; cb_expected_revision exp={1,1};
    assert(cb_plan_board_create(s,random_id,&seed,SLICE("CB"),SLICE("Board"),SLICE(""),&plan)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK); char board[33]; memcpy(board,result.primary_id,33); cb_plan_destroy(plan);
    yyjson_val *image=cb_state_board_at(s->state,0), *columns=yyjson_obj_get(image,"columns");
    char first[33]; memcpy(first,yyjson_get_str(yyjson_obj_get(yyjson_arr_get(columns,0),"id")),33);
    cb_position_anchor anchor={NULL,first};
    assert(cb_plan_column_add(s,random_id,&seed,board,exp,SLICE("Review"),2,anchor,&plan,&actual)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK); char id[33]; memcpy(id,result.primary_id,33); cb_plan_destroy(plan);
    image=cb_state_board_at(s->state,0); columns=yyjson_obj_get(image,"columns");
    assert(yyjson_arr_size(columns)==4 && !strcmp(yyjson_get_str(yyjson_obj_get(yyjson_arr_get(columns,1),"id")),id));
    exp.value=2; cb_slice name=SLICE("Verify"); cb_limit_update limit={1,0};
    assert(cb_plan_column_update(s,board,id,exp,&name,limit,&plan,&actual)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK); cb_plan_destroy(plan);
    exp.value=3; anchor.before=first; anchor.after=NULL;
    assert(cb_plan_column_move(s,board,id,exp,anchor,&plan,&actual)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK); cb_plan_destroy(plan);
    image=cb_state_board_at(s->state,0); columns=yyjson_obj_get(image,"columns");
    assert(!strcmp(yyjson_get_str(yyjson_obj_get(yyjson_arr_get(columns,0),"id")),id));
    exp.value=4; assert(cb_plan_column_move(s,board,id,exp,anchor,&plan,&actual)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK && result.no_op); cb_plan_destroy(plan);
    cb_sim_fs_crash(sim); cb_store_abort(s); s=NULL;
    assert(cb_store_open_core(fs,&s)==CB_OPEN_OK && s->writer.sequence==4);
    cb_store_abort(s); cb_sim_fs_destroy(sim); return 0;
}
