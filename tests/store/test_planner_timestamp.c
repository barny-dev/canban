#include "planner.h"
#include "sim_fs.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdlib.h>
#include <string.h>
static cb_fs_status random_id(void *ctx,unsigned char *out,size_t n)
{ unsigned *x=ctx; ++*x; memset(out,(int)(*x & 255),n); return CB_FS_OK; }
static cb_fs_status clock_now(void *ctx,char out[21])
{ (void)ctx; memcpy(out,"2020-01-01T00:00:00Z",21); return CB_FS_OK; }
#define SLICE(s) (cb_slice){s,sizeof(s)-1}
static void replace_time(cb_store_core *s,const char *board,const char *id,const char *timestamp)
{
    yyjson_val *old=cb_state_card_at(s->state,0); yyjson_mut_doc *m=yyjson_mut_doc_new(NULL); assert(m);
    yyjson_mut_val *image=yyjson_val_mut_copy(m,old),*key=yyjson_mut_strcpy(m,"updated_at"),*value=yyjson_mut_strcpy(m,timestamp);
    assert(image && key && value && yyjson_mut_obj_put(image,key,value)); yyjson_mut_doc_set_root(m,image);
    size_t n; char *text=yyjson_mut_write(m,0,&n); assert(text); yyjson_mut_doc_free(m);
    yyjson_doc *doc=yyjson_read(text,n,0); free(text); assert(doc);
    assert(cb_state_put(s->state,1,board,id,yyjson_doc_get_root(doc))==CB_STATE_VALID); yyjson_doc_free(doc);
}
int main(void)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    unsigned seed=0; cb_store_core *s=NULL; assert(cb_store_create_core(fs,random_id,&seed,&s)==CB_OPEN_OK);
    cb_plan *plan=NULL; cb_plan_result result; uint64_t actual;
    assert(cb_plan_board_create(s,random_id,&seed,SLICE("CB"),SLICE("Board"),SLICE(""),&plan)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK); char board[33]; memcpy(board,result.primary_id,33); cb_plan_destroy(plan);
    yyjson_val *b=cb_state_board_at(s->state,0),*columns=yyjson_obj_get(b,"columns"); char column[33];
    memcpy(column,yyjson_get_str(yyjson_obj_get(yyjson_arr_get(columns,0),"id")),33);
    cb_card_create_request request={column,SLICE("Task"),SLICE(""),NULL,0,NULL,NULL,NULL};
    assert(cb_plan_card_create(s,random_id,&seed,clock_now,NULL,board,&request,&plan)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK); char card[33]; memcpy(card,result.primary_id,33); cb_plan_destroy(plan);
    replace_time(s,board,card,"2024-02-29T23:59:59.999999999Z");
    cb_slice title=SLICE("Updated"); cb_card_update_request update={0}; update.title=&title; cb_expected_revision exp={1,1};
    assert(cb_plan_card_update(s,card,exp,&update,random_id,&seed,clock_now,NULL,&plan,&actual)==CB_PLAN_OK);
    assert(cb_plan_execute(s,plan,&result)==CB_PLAN_OK); cb_plan_destroy(plan);
    assert(yyjson_equals_str(yyjson_obj_get(cb_state_card_at(s->state,0),"updated_at"),"2024-03-01T00:00:00.000000000Z"));
    replace_time(s,board,card,"9999-12-31T23:59:59.999999999Z"); exp.value=2; title=SLICE("Again");
    assert(cb_plan_card_update(s,card,exp,&update,random_id,&seed,clock_now,NULL,&plan,&actual)==CB_PLAN_EXHAUSTED);
    cb_store_abort(s); cb_sim_fs_destroy(sim); return 0;
}
