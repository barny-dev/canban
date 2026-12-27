#include "planner_internal.h"
#include <stdlib.h>
#include <string.h>

static size_t boards(const void *p) { return cb_state_board_count(p); }
static size_t cards(const void *p) { return cb_state_card_count(p); }
static yyjson_val *board_at(const void *p,size_t i) { return cb_state_board_at(p,i); }
static yyjson_val *card_at(const void *p,size_t i) { return cb_state_card_at(p,i); }
static cb_domain_view view(const cb_store_core *core)
{ cb_domain_view v={core->state,boards,cards,board_at,card_at}; return v; }
typedef struct random_input { cb_random_fn fn; void *ctx; } random_input;
typedef struct clock_input { cb_clock_fn fn; void *ctx; } clock_input;
static int get_random(void *p,unsigned char *out,size_t n)
{ random_input *r=p; return r->fn(r->ctx,out,n)==CB_FS_OK?0:1; }
static int get_clock(void *p,char out[21])
{ clock_input *c=p; return c->fn(c->ctx,out)==CB_FS_OK?0:1; }
static cb_plan_status wrap(const cb_store_core *core,cb_domain_plan *domain,cb_plan_status status,cb_plan **out)
{
    if (status!=CB_PLAN_OK) return status;
    cb_plan *plan=calloc(1,sizeof(*plan));
    if (!plan) { cb_domain_plan_destroy(domain); return CB_PLAN_NO_MEMORY; }
    plan->domain=domain; plan->origin=core; plan->base_sequence=core->writer.sequence; *out=plan; return CB_PLAN_OK;
}
#define BEGIN() do { if (out) *out=NULL; if (!core || !core->state || !out) return CB_PLAN_INVALID; } while (0); cb_domain_view v=view(core); cb_domain_plan *d=NULL; cb_plan_status s
#define END() return wrap(core,d,s,out)
cb_plan_status cb_plan_board_create(const cb_store_core *core,cb_random_fn fn,void *ctx,cb_slice p,cb_slice n,cb_slice desc,cb_plan **out)
{ BEGIN(); random_input r={fn,ctx}; if (!fn) return CB_PLAN_INVALID; s=cb_domain_plan_board_create(&v,get_random,&r,p,n,desc,&d); END(); }
cb_plan_status cb_plan_board_create_with_config(const cb_store_core *core,cb_random_fn fn,void *ctx,cb_slice p,cb_slice n,cb_slice desc,const cb_slice *config,cb_plan **out)
{ BEGIN(); random_input r={fn,ctx}; if (!fn) return CB_PLAN_INVALID; s=cb_domain_plan_board_create_with_config(&v,get_random,&r,p,n,desc,config,&d); END(); }
cb_plan_status cb_plan_board_update(const cb_store_core *core,const char *id,cb_expected_revision rev,const cb_slice *name,const cb_slice *desc,cb_plan **out,uint64_t *actual)
{ BEGIN(); s=cb_domain_plan_board_update(&v,id,rev,name,desc,&d,actual); END(); }
cb_plan_status cb_plan_board_update_with_config(const cb_store_core *core,const char *id,cb_expected_revision rev,const cb_slice *name,const cb_slice *desc,cb_optional_text_update config,cb_plan **out,uint64_t *actual)
{ BEGIN(); s=cb_domain_plan_board_update_with_config(&v,id,rev,name,desc,config,&d,actual); END(); }
cb_plan_status cb_plan_board_delete(const cb_store_core *core,const char *id,cb_expected_revision rev,cb_plan **out,uint64_t *actual)
{ BEGIN(); s=cb_domain_plan_board_delete(&v,id,rev,&d,actual); END(); }
cb_plan_status cb_plan_column_add(const cb_store_core *core,cb_random_fn fn,void *ctx,const char *id,cb_expected_revision rev,cb_slice name,uint64_t limit,cb_position_anchor a,cb_plan **out,uint64_t *actual)
{ BEGIN(); random_input r={fn,ctx}; if (!fn) return CB_PLAN_INVALID; s=cb_domain_plan_column_add(&v,get_random,&r,id,rev,name,limit,a,&d,actual); END(); }
cb_plan_status cb_plan_column_update(const cb_store_core *core,const char *board,const char *id,cb_expected_revision rev,const cb_slice *name,cb_limit_update limit,cb_plan **out,uint64_t *actual)
{ BEGIN(); s=cb_domain_plan_column_update(&v,board,id,rev,name,limit,&d,actual); END(); }
cb_plan_status cb_plan_column_move(const cb_store_core *core,const char *board,const char *id,cb_expected_revision rev,cb_position_anchor a,cb_plan **out,uint64_t *actual)
{ BEGIN(); s=cb_domain_plan_column_move(&v,board,id,rev,a,&d,actual); END(); }
cb_plan_status cb_plan_column_delete(const cb_store_core *core,const char *board,const char *id,cb_expected_revision rev,const char *dest,cb_clock_fn fn,void *ctx,cb_plan **out,uint64_t *actual)
{ BEGIN(); clock_input c={fn,ctx}; s=cb_domain_plan_column_delete(&v,board,id,rev,dest,fn?get_clock:NULL,&c,&d,actual); END(); }
cb_plan_status cb_plan_label_add(const cb_store_core *core,cb_random_fn fn,void *ctx,const char *board,cb_expected_revision rev,cb_slice name,cb_plan **out,uint64_t *actual)
{ BEGIN(); random_input r={fn,ctx}; if (!fn) return CB_PLAN_INVALID; s=cb_domain_plan_label_add(&v,get_random,&r,board,rev,name,&d,actual); END(); }
cb_plan_status cb_plan_label_update(const cb_store_core *core,const char *board,const char *id,cb_expected_revision rev,cb_slice name,cb_plan **out,uint64_t *actual)
{ BEGIN(); s=cb_domain_plan_label_update(&v,board,id,rev,name,&d,actual); END(); }
cb_plan_status cb_plan_label_delete(const cb_store_core *core,const char *board,const char *id,cb_expected_revision rev,cb_clock_fn fn,void *ctx,cb_plan **out,uint64_t *actual)
{ BEGIN(); clock_input c={fn,ctx}; s=cb_domain_plan_label_delete(&v,board,id,rev,fn?get_clock:NULL,&c,&d,actual); END(); }
cb_plan_status cb_plan_card_create(const cb_store_core *core,cb_random_fn rnd,void *rctx,cb_clock_fn clk,void *cctx,const char *board,const cb_card_create_request *req,cb_plan **out)
{ BEGIN(); random_input r={rnd,rctx}; clock_input c={clk,cctx}; if (!rnd) return CB_PLAN_INVALID; s=cb_domain_plan_card_create(&v,get_random,&r,clk?get_clock:NULL,&c,board,req,&d); END(); }
cb_plan_status cb_plan_card_update(const cb_store_core *core,const char *id,cb_expected_revision rev,const cb_card_update_request *req,cb_random_fn rnd,void *rctx,cb_clock_fn clk,void *cctx,cb_plan **out,uint64_t *actual)
{ BEGIN(); random_input r={rnd,rctx}; clock_input c={clk,cctx}; s=cb_domain_plan_card_update(&v,id,rev,req,rnd?get_random:NULL,&r,clk?get_clock:NULL,&c,&d,actual); END(); }
cb_plan_status cb_plan_card_move(const cb_store_core *core,const char *id,cb_expected_revision rev,const char *dest,cb_position_anchor a,cb_clock_fn fn,void *ctx,cb_plan **out,uint64_t *actual)
{ BEGIN(); clock_input c={fn,ctx}; s=cb_domain_plan_card_move(&v,id,rev,dest,a,fn?get_clock:NULL,&c,&d,actual); END(); }
cb_plan_status cb_plan_card_delete(const cb_store_core *core,const char *id,cb_expected_revision rev,cb_plan **out,uint64_t *actual)
{ BEGIN(); s=cb_domain_plan_card_delete(&v,id,rev,&d,actual); END(); }
#undef BEGIN
#undef END
const char *cb_plan_changes(const cb_plan *p,size_t *length)
{ if (length) *length=p?p->size:0; return p?p->payload:NULL; }
const char *cb_plan_primary_id(const cb_plan *p) { return p?p->domain->primary:NULL; }
const cb_state *cb_plan_result_state(const cb_plan *p,const cb_store_core *core)
{ return p && p->candidate?p->candidate:core?core->state:NULL; }
void cb_plan_destroy(cb_plan *plan)
{ if (plan) { cb_domain_plan_destroy(plan->domain); cb_state_destroy(plan->candidate); free(plan->payload); free(plan); } }
