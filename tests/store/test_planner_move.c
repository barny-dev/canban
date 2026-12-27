#include "planner.h"
#include "sim_fs.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <string.h>
static cb_fs_status random_id(void *ctx,unsigned char *out,size_t n)
{ unsigned *x=ctx; ++*x; memset(out,(int)(*x & 255),n); return CB_FS_OK; }
static cb_fs_status clock_now(void *ctx,char out[21])
{ (void)ctx; memcpy(out,"2026-12-27T00:00:00Z",21); return CB_FS_OK; }
#define SLICE(s) (cb_slice){s,sizeof(s)-1}
int main(void)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    unsigned seed=0; cb_store_core *s=NULL; assert(cb_store_create_core(fs,random_id,&seed,&s)==CB_OPEN_OK);
    cb_plan *plan=NULL; cb_plan_result result; uint64_t actual; cb_expected_revision exp={1,1};
    assert(cb_plan_board_create(s,random_id,&seed,SLICE("CB"),SLICE("Board"),SLICE(""),&plan)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK); char board[33]; memcpy(board,result.primary_id,33); cb_plan_destroy(plan);
    yyjson_val *image=cb_state_board_at(s->state,0),*columns=yyjson_obj_get(image,"columns");
    char first[33],second[33]; memcpy(first,yyjson_get_str(yyjson_obj_get(yyjson_arr_get(columns,0),"id")),33);
    memcpy(second,yyjson_get_str(yyjson_obj_get(yyjson_arr_get(columns,1),"id")),33);
    cb_card_create_request req={first,SLICE("One"),SLICE(""),NULL,0,NULL,NULL,NULL};
    assert(cb_plan_card_create(s,random_id,&seed,clock_now,NULL,board,&req,&plan)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK); char one[33]; memcpy(one,result.primary_id,33); cb_plan_destroy(plan);
    req.title=SLICE("Two"); assert(cb_plan_card_create(s,random_id,&seed,clock_now,NULL,board,&req,&plan)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK); char two[33]; memcpy(two,result.primary_id,33); cb_plan_destroy(plan);
    cb_position_anchor anchor={one,NULL};
    assert(cb_plan_card_move(s,two,exp,first,anchor,clock_now,NULL,&plan,&actual)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK); cb_plan_destroy(plan);
    yyjson_val *moved=cb_state_card_at(s->state,1);
    assert(!strcmp(yyjson_get_str(yyjson_obj_get(moved,"id")),two) && yyjson_get_uint(yyjson_obj_get(moved,"position"))==512);
    exp.value=2; assert(cb_plan_card_move(s,two,exp,first,anchor,clock_now,NULL,&plan,&actual)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK && result.no_op); cb_plan_destroy(plan);
    /* A nonempty column needs a destination, and WIP applies to relocation. */
    exp.value=3; cb_limit_update limit={1,1};
    assert(cb_plan_column_update(s,board,second,exp,NULL,limit,&plan,&actual)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK); cb_plan_destroy(plan);
    exp.value=4; assert(cb_plan_column_delete(s,board,first,exp,NULL,clock_now,NULL,&plan,&actual)==CB_PLAN_INVALID);
    assert(cb_plan_column_delete(s,board,first,exp,second,clock_now,NULL,&plan,&actual)==CB_PLAN_WIP_LIMIT);
    limit.value=2; assert(cb_plan_column_update(s,board,second,exp,NULL,limit,&plan,&actual)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK); cb_plan_destroy(plan);
    exp.value=5; assert(cb_plan_column_delete(s,board,first,exp,second,clock_now,NULL,&plan,&actual)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK); cb_plan_destroy(plan);
    assert(cb_state_validate_all(s->state)==CB_STATE_VALID && cb_state_card_count(s->state)==2);
    for (size_t i=0;i<2;++i) assert(!strcmp(yyjson_get_str(yyjson_obj_get(cb_state_card_at(s->state,i),"column_id")),second));
    cb_sim_fs_crash(sim); cb_store_abort(s); s=NULL;
    assert(cb_store_open_core(fs,&s)==CB_OPEN_OK && cb_state_card_count(s->state)==2);
    cb_store_abort(s); cb_sim_fs_destroy(sim); return 0;
}
