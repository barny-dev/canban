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
    yyjson_val *image=cb_state_board_at(s->state,0), *columns=yyjson_obj_get(image,"columns");
    char column[33]; memcpy(column,yyjson_get_str(yyjson_obj_get(yyjson_arr_get(columns,0),"id")),33);
    assert(cb_plan_label_add(s,random_id,&seed,board,exp,SLICE("urgent"),&plan,&actual)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK); char label[33]; memcpy(label,result.primary_id,33); cb_plan_destroy(plan);
    exp.value=2; cb_limit_update limit={1,1};
    assert(cb_plan_column_update(s,board,column,exp,NULL,limit,&plan,&actual)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK); cb_plan_destroy(plan);
    const char *labels[]={label};
    cb_card_create_request request={column,SLICE("Task"),SLICE(""),labels,1,NULL,NULL,NULL};
    assert(cb_plan_card_create(s,random_id,&seed,clock_now,NULL,board,&request,&plan)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK); char card[33]; memcpy(card,result.primary_id,33); cb_plan_destroy(plan);
    assert(cb_state_card_count(s->state)==1);
    image=cb_state_card_at(s->state,0); assert(yyjson_get_uint(yyjson_obj_get(image,"number"))==1);
    assert(cb_plan_card_create(s,random_id,&seed,clock_now,NULL,board,&request,&plan)==CB_PLAN_WIP_LIMIT);
    exp.value=4; assert(cb_plan_label_delete(s,board,label,exp,clock_now,NULL,&plan,&actual)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK); cb_plan_destroy(plan);
    image=cb_state_card_at(s->state,0);
    assert(!strcmp(yyjson_get_str(yyjson_obj_get(image,"id")),card) && yyjson_get_uint(yyjson_obj_get(image,"revision"))==2);
    assert(yyjson_arr_size(yyjson_obj_get(image,"labels"))==0);
    assert(yyjson_equals_str(yyjson_obj_get(image,"updated_at"),"2026-12-27T00:00:00.000000001Z"));
    cb_expected_revision card_exp={1,2}; cb_slice title=SLICE("Updated task");
    cb_checklist_update_item item={NULL,SLICE("First step"),0};
    cb_card_update_request update={0}; update.title=&title; update.checklist_present=1; update.checklist=&item; update.checklist_count=1;
    assert(cb_plan_card_update(s,card,card_exp,&update,random_id,&seed,clock_now,NULL,&plan,&actual)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK); cb_plan_destroy(plan);
    image=cb_state_card_at(s->state,0); assert(yyjson_get_uint(yyjson_obj_get(image,"revision"))==3);
    assert(yyjson_equals_str(yyjson_obj_get(image,"updated_at"),"2026-12-27T00:00:00.000000002Z"));
    yyjson_val *items=yyjson_obj_get(image,"checklist"); assert(yyjson_arr_size(items)==1);
    char item_id[33]; memcpy(item_id,yyjson_get_str(yyjson_obj_get(yyjson_arr_get(items,0),"id")),33);
    item.id=item_id; update.title=NULL; card_exp.value=3;
    assert(cb_plan_card_update(s,card,card_exp,&update,random_id,&seed,clock_now,NULL,&plan,&actual)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK && result.no_op); cb_plan_destroy(plan);
    cb_checklist_update_item duplicate[2]={item,item}; update.checklist=duplicate; update.checklist_count=2;
    cb_sim_fs_fail_after(sim,0);
    assert(cb_plan_card_update(s,card,card_exp,&update,random_id,&seed,clock_now,NULL,&plan,&actual)==CB_PLAN_INVALID);
    assert(cb_sim_fs_calls(sim)==0);
    duplicate[0].id="ffffffffffffffffffffffffffffffff"; update.checklist_count=1;
    assert(cb_plan_card_update(s,card,card_exp,&update,random_id,&seed,clock_now,NULL,&plan,&actual)==CB_PLAN_INVALID);
    assert(cb_sim_fs_calls(sim)==0);
    cb_checklist_update_item pair[2]={item,{NULL,SLICE("Second step"),1}};
    update.checklist=pair; update.checklist_count=2;
    assert(cb_plan_card_update(s,card,card_exp,&update,random_id,&seed,clock_now,NULL,&plan,&actual)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK); cb_plan_destroy(plan);
    image=cb_state_card_at(s->state,0); items=yyjson_obj_get(image,"checklist");
    char second_id[33]; memcpy(second_id,yyjson_get_str(yyjson_obj_get(yyjson_arr_get(items,1),"id")),33);
    cb_checklist_update_item reversed[2]={{second_id,SLICE("Second step"),1},item};
    update.checklist=reversed; card_exp.value=4;
    assert(cb_plan_card_update(s,card,card_exp,&update,random_id,&seed,clock_now,NULL,&plan,&actual)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK); cb_plan_destroy(plan);
    image=cb_state_card_at(s->state,0); items=yyjson_obj_get(image,"checklist");
    assert(yyjson_equals_str(yyjson_obj_get(yyjson_arr_get(items,0),"id"),second_id));
    assert(yyjson_equals_str(yyjson_obj_get(yyjson_arr_get(items,1),"id"),item_id));
    update.checklist=reversed; update.checklist_count=1; card_exp.value=5;
    assert(cb_plan_card_update(s,card,card_exp,&update,random_id,&seed,clock_now,NULL,&plan,&actual)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK); cb_plan_destroy(plan);
    image=cb_state_card_at(s->state,0); items=yyjson_obj_get(image,"checklist");
    assert(yyjson_arr_size(items)==1 && yyjson_equals_str(yyjson_obj_get(yyjson_arr_get(items,0),"id"),second_id));
    cb_sim_fs_crash(sim); cb_store_abort(s); s=NULL;
    assert(cb_store_open_core(fs,&s)==CB_OPEN_OK);
    image=cb_state_card_at(s->state,0); items=yyjson_obj_get(image,"checklist");
    assert(yyjson_get_uint(yyjson_obj_get(image,"revision"))==6 && yyjson_arr_size(items)==1);
    assert(yyjson_equals_str(yyjson_obj_get(yyjson_arr_get(items,0),"id"),second_id));
    card_exp.value=5; assert(cb_plan_card_delete(s,card,card_exp,&plan,&actual)==CB_PLAN_CONFLICT && actual==6);
    card_exp.value=6; assert(cb_plan_card_delete(s,card,card_exp,&plan,&actual)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK); cb_plan_destroy(plan);
    request.labels=NULL; request.label_count=0;
    assert(cb_plan_card_create(s,random_id,&seed,clock_now,NULL,board,&request,&plan)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK); cb_plan_destroy(plan);
    image=cb_state_card_at(s->state,0); assert(yyjson_get_uint(yyjson_obj_get(image,"number"))==2);
    cb_sim_fs_crash(sim); cb_store_abort(s); s=NULL;
    assert(cb_store_open_core(fs,&s)==CB_OPEN_OK && s->writer.sequence==11 && cb_state_card_count(s->state)==1);
    cb_store_abort(s); cb_sim_fs_destroy(sim); return 0;
}

