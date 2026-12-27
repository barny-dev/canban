#include "planner_internal.h"
#include <stdlib.h>
#include <string.h>

static size_t boards(const void *p) { return cb_state_board_count(p); }
static size_t cards(const void *p) { return cb_state_card_count(p); }
static yyjson_val *board_at(const void *p,size_t i) { return cb_state_board_at(p,i); }
static yyjson_val *card_at(const void *p,size_t i) { return cb_state_card_at(p,i); }
static cb_plan_status wrap(const cb_store_core *core,cb_domain_plan *domain,cb_plan_status status,cb_plan **out)
{
    if (status!=CB_PLAN_OK) return status;
    cb_plan *plan=calloc(1,sizeof(*plan));
    if (!plan) { cb_domain_plan_destroy(domain); return CB_PLAN_NO_MEMORY; }
    plan->domain=domain; plan->origin=core; plan->base_sequence=core->writer.sequence; *out=plan; return CB_PLAN_OK;
}
cb_plan_status cb_plan_command(const cb_store_core *core,const cb_command *command,
    cb_random_fn rnd,void *rctx,cb_clock_fn clock,void *cctx,cb_plan **out,uint64_t *actual)
{
    if (out) *out=NULL;
    if (actual) *actual=0;
    if (!core || !core->state || !command || !out || !actual) return CB_PLAN_INVALID;
    cb_domain_view v={core->state,boards,cards,board_at,card_at};
    cb_domain_inputs in={0}; in.current_sequence=core->writer.sequence;
    char *ids=NULL; cb_domain_plan *d=NULL;
    cb_domain_needed need; cb_plan_status s;
    /* Each planning attempt is pure. Obtain only the missing input after it
     * returns, then replay with the same cached values and committed view. */
    for (;;) {
        s=cb_domain_plan_command(&v,command,&in,&need,&d,actual);
        if (s!=CB_PLAN_INPUT_REQUIRED || need==CB_DOMAIN_NOTHING) break;
        if (need==CB_DOMAIN_ID) {
            if (!rnd) { s=CB_PLAN_IO; break; }
            if (in.id_count>=SIZE_MAX/33) { s=CB_PLAN_NO_MEMORY; break; }
            char *next=realloc(ids,(in.id_count+1)*33);
            if (!next) { s=CB_PLAN_NO_MEMORY; break; }
            ids=next;
            unsigned char bytes[16];
            if (rnd(rctx,bytes,sizeof(bytes))!=CB_FS_OK) { s=CB_PLAN_IO; break; }
            static const char hex[]="0123456789abcdef";
            char *id=ids+in.id_count*33;
            for (size_t i=0;i<16;++i) { id[i*2]=hex[bytes[i]>>4]; id[i*2+1]=hex[bytes[i]&15]; }
            id[32]='\0'; ++in.id_count; in.ids=ids;
        } else {
            if (!clock || clock(cctx,in.timestamp)!=CB_FS_OK) { s=CB_PLAN_IO; break; }
            in.has_timestamp=1;
        }
    }
    free(ids); return wrap(core,d,s,out);
}
#define RUN() return cb_plan_command(core,&command,rnd,rctx,clock,cctx,out,actual)
#define DECLARE(kind_value) cb_command command={0}; command.kind=kind_value; cb_random_fn rnd=NULL; void *rctx=NULL; cb_clock_fn clock=NULL; void *cctx=NULL
cb_plan_status cb_plan_board_create(const cb_store_core *core,cb_random_fn fn,void *ctx,cb_slice p,cb_slice n,cb_slice desc,cb_plan **out)
{ uint64_t value=0,*actual=&value; DECLARE(CB_BOARD_CREATE); rnd=fn; rctx=ctx; command.as.board_create.prefix=p; command.as.board_create.name=n; command.as.board_create.description=desc; if (!fn) { if (out) *out=NULL; return CB_PLAN_INVALID; } RUN(); }
cb_plan_status cb_plan_board_create_with_config(const cb_store_core *core,cb_random_fn fn,void *ctx,cb_slice p,cb_slice n,cb_slice desc,const cb_slice *config,cb_plan **out)
{ uint64_t value=0,*actual=&value; DECLARE(CB_BOARD_CREATE); rnd=fn; rctx=ctx; command.as.board_create.prefix=p; command.as.board_create.name=n; command.as.board_create.description=desc; command.as.board_create.config_json=config; if (!fn) { if (out) *out=NULL; return CB_PLAN_INVALID; } RUN(); }
cb_plan_status cb_plan_board_update(const cb_store_core *core,const char *id,cb_expected_revision rev,const cb_slice *name,const cb_slice *desc,cb_plan **out,uint64_t *actual)
{ DECLARE(CB_BOARD_UPDATE); command.board_id=id; command.expected=rev; command.as.board_update.name=name; command.as.board_update.description=desc; RUN(); }
cb_plan_status cb_plan_board_update_with_config(const cb_store_core *core,const char *id,cb_expected_revision rev,const cb_slice *name,const cb_slice *desc,cb_optional_text_update config,cb_plan **out,uint64_t *actual)
{ DECLARE(CB_BOARD_UPDATE); command.board_id=id; command.expected=rev; command.as.board_update.name=name; command.as.board_update.description=desc; command.as.board_update.config_json=config; RUN(); }
cb_plan_status cb_plan_board_delete(const cb_store_core *core,const char *id,cb_expected_revision rev,cb_plan **out,uint64_t *actual)
{ DECLARE(CB_BOARD_DELETE); command.board_id=id; command.expected=rev; RUN(); }
cb_plan_status cb_plan_column_add(const cb_store_core *core,cb_random_fn fn,void *ctx,const char *id,cb_expected_revision rev,cb_slice name,uint64_t limit,cb_position_anchor a,cb_plan **out,uint64_t *actual)
{ DECLARE(CB_COLUMN_ADD); rnd=fn; rctx=ctx; command.board_id=id; command.expected=rev; command.as.column_add.name=name; command.as.column_add.wip_limit=limit; command.as.column_add.anchor=a; RUN(); }
cb_plan_status cb_plan_column_update(const cb_store_core *core,const char *board,const char *id,cb_expected_revision rev,const cb_slice *name,cb_limit_update limit,cb_plan **out,uint64_t *actual)
{ DECLARE(CB_COLUMN_UPDATE); command.board_id=board; command.entity_id=id; command.expected=rev; command.as.column_update.name=name; command.as.column_update.limit=limit; RUN(); }
cb_plan_status cb_plan_column_move(const cb_store_core *core,const char *board,const char *id,cb_expected_revision rev,cb_position_anchor a,cb_plan **out,uint64_t *actual)
{ DECLARE(CB_COLUMN_MOVE); command.board_id=board; command.entity_id=id; command.expected=rev; command.as.column_move.anchor=a; RUN(); }
cb_plan_status cb_plan_column_delete(const cb_store_core *core,const char *board,const char *id,cb_expected_revision rev,const char *dest,cb_clock_fn fn,void *ctx,cb_plan **out,uint64_t *actual)
{ DECLARE(CB_COLUMN_DELETE); clock=fn; cctx=ctx; command.board_id=board; command.entity_id=id; command.expected=rev; command.as.column_delete.destination=dest; RUN(); }
cb_plan_status cb_plan_label_add(const cb_store_core *core,cb_random_fn fn,void *ctx,const char *board,cb_expected_revision rev,cb_slice name,cb_plan **out,uint64_t *actual)
{ DECLARE(CB_LABEL_ADD); rnd=fn; rctx=ctx; command.board_id=board; command.expected=rev; command.as.label.name=name; RUN(); }
cb_plan_status cb_plan_label_update(const cb_store_core *core,const char *board,const char *id,cb_expected_revision rev,cb_slice name,cb_plan **out,uint64_t *actual)
{ DECLARE(CB_LABEL_UPDATE); command.board_id=board; command.entity_id=id; command.expected=rev; command.as.label.name=name; RUN(); }
cb_plan_status cb_plan_label_delete(const cb_store_core *core,const char *board,const char *id,cb_expected_revision rev,cb_clock_fn fn,void *ctx,cb_plan **out,uint64_t *actual)
{ DECLARE(CB_LABEL_DELETE); clock=fn; cctx=ctx; command.board_id=board; command.entity_id=id; command.expected=rev; RUN(); }
cb_plan_status cb_plan_card_create(const cb_store_core *core,cb_random_fn fn,void *ctx,cb_clock_fn clk,void *c, const char *board,const cb_card_create_request *req,cb_plan **out)
{ uint64_t value=0,*actual=&value; DECLARE(CB_CARD_CREATE); if (!req || !fn) { if (out) *out=NULL; return CB_PLAN_INVALID; } rnd=fn; rctx=ctx; clock=clk; cctx=c; command.board_id=board; command.as.card_create=*req; RUN(); }
cb_plan_status cb_plan_card_update(const cb_store_core *core,const char *id,cb_expected_revision rev,const cb_card_update_request *req,cb_random_fn fn,void *ctx,cb_clock_fn clk,void *c,cb_plan **out,uint64_t *actual)
{ DECLARE(CB_CARD_UPDATE); if (!req) { if (out) *out=NULL; if (actual) *actual=0; return CB_PLAN_INVALID; } rnd=fn; rctx=ctx; clock=clk; cctx=c; command.entity_id=id; command.expected=rev; command.as.card_update=*req; RUN(); }
cb_plan_status cb_plan_card_move(const cb_store_core *core,const char *id,cb_expected_revision rev,const char *dest,cb_position_anchor a,cb_clock_fn fn,void *ctx,cb_plan **out,uint64_t *actual)
{ DECLARE(CB_CARD_MOVE); clock=fn; cctx=ctx; command.entity_id=id; command.expected=rev; command.as.card_move.destination=dest; command.as.card_move.anchor=a; RUN(); }
cb_plan_status cb_plan_card_delete(const cb_store_core *core,const char *id,cb_expected_revision rev,cb_plan **out,uint64_t *actual)
{ DECLARE(CB_CARD_DELETE); command.entity_id=id; command.expected=rev; RUN(); }
#undef RUN
#undef DECLARE
const char *cb_plan_changes(const cb_plan *p,size_t *length)
{ if (length) *length=p?p->size:0; return p?p->payload:NULL; }
const char *cb_plan_primary_id(const cb_plan *p) { return p?p->domain->primary:NULL; }
const cb_state *cb_plan_result_state(const cb_plan *p,const cb_store_core *core)
{ return p && p->candidate?p->candidate:core?core->state:NULL; }
void cb_plan_destroy(cb_plan *plan)
{ if (plan) { cb_domain_plan_destroy(plan->domain); cb_state_destroy(plan->candidate); free(plan->payload); free(plan); } }
