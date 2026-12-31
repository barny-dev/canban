#include "canban/store.h"
#include "store_internal.h"
#include "planner.h"
#include "planner_internal.h"
#include "validation.h"
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

static cb_status open_status(cb_store_open_status s)
{
    switch (s) {
    case CB_OPEN_OK: return CB_OK; case CB_OPEN_INVALID: return CB_INVALID_ARGUMENT;
    case CB_OPEN_BUSY: return CB_BUSY; case CB_OPEN_EXISTS: return CB_ALREADY_EXISTS;
    case CB_OPEN_CORRUPT: return CB_CORRUPT; case CB_OPEN_UNSUPPORTED: return CB_UNSUPPORTED_VERSION;
    case CB_OPEN_NO_MEMORY: return CB_INTERNAL; default: return CB_IO_ERROR;
    }
}
static cb_status plan_status(cb_plan_status s)
{
    switch (s) {
    case CB_PLAN_OK: return CB_OK; case CB_PLAN_INVALID: return CB_INVALID_ARGUMENT;
    case CB_PLAN_NOT_FOUND: return CB_NOT_FOUND; case CB_PLAN_EXISTS: return CB_ALREADY_EXISTS;
    case CB_PLAN_CONFLICT: return CB_CONFLICT; case CB_PLAN_WIP_LIMIT: return CB_WIP_LIMIT;
    case CB_PLAN_TOO_LARGE: return CB_TOO_LARGE; case CB_PLAN_EXHAUSTED: return CB_EXHAUSTED;
    case CB_PLAN_OUTCOME_UNKNOWN: return CB_OUTCOME_UNKNOWN; case CB_PLAN_NO_MEMORY: return CB_INTERNAL;
    default: return CB_IO_ERROR;
    }
}
static cb_status init_store(cb_fs *fs,const cb_store_options *options,cb_store **out,int create)
{
    if (out) *out=NULL;
    if (!out || !fs || !options || !options->random || !options->clock || !options->monotonic) return CB_INVALID_ARGUMENT;
    cb_store *store=calloc(1,sizeof(*store)); if (!store) return CB_INTERNAL;
    store->options=*options;
    cb_store_open_status s=create?cb_store_create_core(fs,options->random,options->random_ctx,&store->core)
                                 :cb_store_open_core(fs,&store->core);
    if (s!=CB_OPEN_OK) { free(store); return open_status(s); }
    store->reclaim_pending=store->core->reclaim_pending;
    if (store->core->writer.sequence>store->core->manifest.checkpoint_sequence) {
        store->dirty_transactions=store->core->writer.sequence-store->core->manifest.checkpoint_sequence;
        if (options->monotonic(options->monotonic_ctx,&store->dirty_since)==CB_FS_OK) {
            store->dirty_since_valid=1; store->last_clock=store->dirty_since;
        } else store->clock_anomaly=1;
    }
    *out=store; return CB_OK;
}
cb_status cb_store_create(cb_fs *fs,const cb_store_options *options,cb_store **out)
{ return init_store(fs,options,out,1); }
cb_status cb_store_open(cb_fs *fs,const cb_store_options *options,cb_store **out)
{ return init_store(fs,options,out,0); }
static yyjson_val *find_primary(const cb_state *state,const char *id)
{
    for (size_t i=0;i<cb_state_card_count(state);++i) {
        yyjson_val *v=cb_state_card_at(state,i);
        if (yyjson_equals_str(yyjson_obj_get(v,"id"),id)) return v;
    }
    for (size_t i=0;i<cb_state_board_count(state);++i) {
        yyjson_val *v=cb_state_board_at(state,i);
        if (yyjson_equals_str(yyjson_obj_get(v,"id"),id)) return v;
        const char *names[]={"columns","labels"};
        for (size_t j=0;j<2;++j) {
            yyjson_val *arr=yyjson_obj_get(v,names[j]),*item; size_t k,n;
            yyjson_arr_foreach(arr,k,n,item) if (yyjson_equals_str(yyjson_obj_get(item,"id"),id)) return item;
        }
    }
    return NULL;
}
cb_status cb_store_execute(cb_store *s,const cb_command *command,cb_commit_result *out)
{
    if (out) memset(out,0,sizeof(*out));
    if (!s || !s->core || !command || !out) return CB_INVALID_ARGUMENT;
    if (s->degraded) return s->degraded==2?CB_CORRUPT:CB_IO_ERROR;
    if (s->core->writer.poisoned) return CB_OUTCOME_UNKNOWN;
    cb_plan *plan=NULL; uint64_t actual=0; cb_plan_status status;
    cb_store_core *core=s->core; const cb_store_options *o=&s->options;
    switch (command->kind) {
    case CB_BOARD_CREATE: status=cb_plan_board_create_with_config(core,o->random,o->random_ctx,command->as.board_create.prefix,command->as.board_create.name,command->as.board_create.description,command->as.board_create.config_json,&plan); break;
    case CB_BOARD_UPDATE: status=cb_plan_board_update_with_config(core,command->board_id,command->expected,command->as.board_update.name,command->as.board_update.description,command->as.board_update.config_json,&plan,&actual); break;
    case CB_BOARD_DELETE: status=cb_plan_board_delete(core,command->board_id,command->expected,&plan,&actual); break;
    case CB_COLUMN_ADD: status=cb_plan_column_add(core,o->random,o->random_ctx,command->board_id,command->expected,command->as.column_add.name,command->as.column_add.wip_limit,command->as.column_add.anchor,&plan,&actual); break;
    case CB_COLUMN_UPDATE: status=cb_plan_column_update(core,command->board_id,command->entity_id,command->expected,command->as.column_update.name,command->as.column_update.limit,&plan,&actual); break;
    case CB_COLUMN_MOVE: status=cb_plan_column_move(core,command->board_id,command->entity_id,command->expected,command->as.column_move.anchor,&plan,&actual); break;
    case CB_COLUMN_DELETE: status=cb_plan_column_delete(core,command->board_id,command->entity_id,command->expected,command->as.column_delete.destination,o->clock,o->clock_ctx,&plan,&actual); break;
    case CB_LABEL_ADD: status=cb_plan_label_add(core,o->random,o->random_ctx,command->board_id,command->expected,command->as.label.name,&plan,&actual); break;
    case CB_LABEL_UPDATE: status=cb_plan_label_update(core,command->board_id,command->entity_id,command->expected,command->as.label.name,&plan,&actual); break;
    case CB_LABEL_DELETE: status=cb_plan_label_delete(core,command->board_id,command->entity_id,command->expected,o->clock,o->clock_ctx,&plan,&actual); break;
    case CB_CARD_CREATE: status=cb_plan_card_create(core,o->random,o->random_ctx,o->clock,o->clock_ctx,command->board_id,&command->as.card_create,&plan); break;
    case CB_CARD_UPDATE: status=cb_plan_card_update(core,command->entity_id,command->expected,&command->as.card_update,o->random,o->random_ctx,o->clock,o->clock_ctx,&plan,&actual); break;
    case CB_CARD_MOVE: status=cb_plan_card_move(core,command->entity_id,command->expected,command->as.card_move.destination,command->as.card_move.anchor,o->clock,o->clock_ctx,&plan,&actual); break;
    case CB_CARD_DELETE: status=cb_plan_card_delete(core,command->entity_id,command->expected,&plan,&actual); break;
    default: return CB_INVALID_ARGUMENT;
    }
    out->actual_revision=actual;
    if (status!=CB_PLAN_OK) return plan_status(status);
    status=cb_plan_prepare(core,plan);
    if (status!=CB_PLAN_OK) { cb_plan_destroy(plan); return plan_status(status); }
    size_t size=0; const char *changes=cb_plan_changes(plan,&size);
    if (changes) {
        out->changes_json=malloc(size+1);
        if (!out->changes_json) { cb_plan_destroy(plan); return CB_INTERNAL; }
        memcpy(out->changes_json,changes,size); out->changes_json[size]='\0'; out->changes_length=size;
    }
    yyjson_val *primary=find_primary(cb_plan_result_state(plan,core),cb_plan_primary_id(plan));
    if (primary) {
        out->primary_json=yyjson_val_write(primary,0,&out->primary_length);
        if (!out->primary_json) { cb_commit_result_free(out); cb_plan_destroy(plan); return CB_INTERNAL; }
    }
    cb_plan_result result; status=cb_plan_execute(core,plan,&result); cb_plan_destroy(plan);
    if (status!=CB_PLAN_OK) { cb_commit_result_free(out); return plan_status(status); }
    out->sequence=result.sequence; out->no_op=result.no_op; memcpy(out->primary_id,result.primary_id,33);
    if (!result.no_op) {
        if (!s->dirty_transactions) {
            s->dirty_since_valid=s->options.monotonic(s->options.monotonic_ctx,&s->dirty_since)==CB_FS_OK;
            if (s->dirty_since_valid) s->last_clock=s->dirty_since;
            else s->clock_anomaly=1;
        }
        if (s->dirty_transactions<UINT64_MAX) ++s->dirty_transactions;
    }
    out->maintenance_status=cb_store_poll(s);
    return CB_OK;
}
void cb_commit_result_free(cb_commit_result *out)
{ if (out) { free(out->changes_json); free(out->primary_json); memset(out,0,sizeof(*out)); } }
void cb_query_result_free(cb_query_result *out)
{ if (out) { free(out->json); memset(out,0,sizeof(*out)); } }

typedef struct query_row { yyjson_val *image; const char *id,*board; size_t column; uint64_t position; } query_row;
static int board_row_cmp(const void *a,const void *b)
{ const query_row *x=a,*y=b; return strcmp(x->id,y->id); }
static int card_row_cmp(const void *a,const void *b)
{
    const query_row *x=a,*y=b; int n=strcmp(x->board,y->board); if (n) return n;
    if (x->column!=y->column) return (x->column>y->column)-(x->column<y->column);
    if (x->position!=y->position) return (x->position>y->position)-(x->position<y->position);
    return strcmp(x->id,y->id);
}
static yyjson_val *lookup_board(const cb_state *state,const char *id)
{ return cb_state_find_board(state,id); }
static int contains(yyjson_val *v,const cb_slice *needle)
{
    if (!needle) return 1;
    const char *s=yyjson_get_str(v); size_t n=yyjson_get_len(v);
    if (needle->length>n) return 0;
    if (!needle->length) return 1;
    for (size_t i=0;i<=n-needle->length;++i) if (!memcmp(s+i,needle->data,needle->length)) return 1;
    return 0;
}
static int same_slice(yyjson_val *v,const cb_slice *needle)
{ return yyjson_is_str(v) && yyjson_get_len(v)==needle->length && !memcmp(yyjson_get_str(v),needle->data,needle->length); }
cb_status cb_store_query(cb_store *s,const cb_query *q,cb_query_result *out)
{
    if (out) memset(out,0,sizeof(*out));
    if (!s || !s->core || !q || !out || q->kind<CB_GET_BOARD || q->kind>CB_LIST_CARDS) return CB_INVALID_ARGUMENT;
    if ((q->kind==CB_GET_BOARD || q->kind==CB_GET_CARD) && (!q->id || !cb_valid_id(q->id,strlen(q->id)))) return CB_INVALID_ARGUMENT;
    if ((q->board_id && !cb_valid_id(q->board_id,strlen(q->board_id))) ||
        (q->column_id && !cb_valid_id(q->column_id,strlen(q->column_id))) ||
        (q->label_id && !cb_valid_id(q->label_id,strlen(q->label_id))) ||
        (q->assignee && !cb_valid_text(q->assignee->data,q->assignee->length,512,1,0)) ||
        (q->search && !cb_valid_text(q->search->data,q->search->length,256u*1024u,1,1))) return CB_INVALID_ARGUMENT;
    const cb_state *state=s->core->state;
    if (q->kind==CB_GET_BOARD || q->kind==CB_GET_CARD) {
        size_t count=q->kind==CB_GET_BOARD?cb_state_board_count(state):cb_state_card_count(state);
        yyjson_val *match=NULL;
        for (size_t i=0;i<count;++i) {
            yyjson_val *v=q->kind==CB_GET_BOARD?cb_state_board_at(state,i):cb_state_card_at(state,i);
            if (yyjson_equals_str(yyjson_obj_get(v,"id"),q->id)) { match=v; break; }
        }
        if (!match) return CB_NOT_FOUND;
        out->json=yyjson_val_write(match,0,&out->length); if (!out->json) return CB_INTERNAL;
        out->sequence=s->core->writer.sequence; return CB_OK;
    }
    int cards=q->kind==CB_LIST_CARDS;
    size_t max=cards?cb_state_card_count(state):cb_state_board_count(state);
    if (max>SIZE_MAX/sizeof(query_row)) return CB_INTERNAL;
    query_row *rows=max?malloc(max*sizeof(*rows)):NULL; if (max && !rows) return CB_INTERNAL;
    size_t count=0;
    for (size_t i=0;i<max;++i) {
        yyjson_val *v=cards?cb_state_card_at(state,i):cb_state_board_at(state,i);
        const char *id=yyjson_get_str(yyjson_obj_get(v,"id"));
        if (!cards) { rows[count++]=(query_row){v,id,NULL,0,0}; continue; }
        const char *board_id=yyjson_get_str(yyjson_obj_get(v,"board_id"));
        const char *column_id=yyjson_get_str(yyjson_obj_get(v,"column_id"));
        if ((q->board_id && strcmp(q->board_id,board_id)) || (q->column_id && strcmp(q->column_id,column_id)) ||
            (q->assignee && !same_slice(yyjson_obj_get(v,"assignee"),q->assignee)) ||
            (q->search && !contains(yyjson_obj_get(v,"title"),q->search) && !contains(yyjson_obj_get(v,"description"),q->search))) continue;
        if (q->label_id) {
            yyjson_val *labels=yyjson_obj_get(v,"labels"),*label; size_t j,n; int found=0;
            yyjson_arr_foreach(labels,j,n,label) if (yyjson_equals_str(label,q->label_id)) { found=1; break; }
            if (!found) continue;
        }
        yyjson_val *board=lookup_board(state,board_id); if (!board) { free(rows); return CB_CORRUPT; }
        yyjson_val *columns=yyjson_obj_get(board,"columns"),*column; size_t j,n,order=SIZE_MAX;
        yyjson_arr_foreach(columns,j,n,column) if (yyjson_equals_str(yyjson_obj_get(column,"id"),column_id)) { order=j; break; }
        if (order==SIZE_MAX) { free(rows); return CB_CORRUPT; }
        rows[count++]=(query_row){v,id,board_id,order,yyjson_get_uint(yyjson_obj_get(v,"position"))};
    }
    if (count) qsort(rows,count,sizeof(*rows),cards?card_row_cmp:board_row_cmp);
    yyjson_mut_doc *doc=yyjson_mut_doc_new(NULL); yyjson_mut_val *array=doc?yyjson_mut_arr(doc):NULL;
    if (!array) { free(rows); yyjson_mut_doc_free(doc); return CB_INTERNAL; }
    yyjson_mut_doc_set_root(doc,array);
    for (size_t i=0;i<count;++i) {
        yyjson_mut_val *copy=yyjson_val_mut_copy(doc,rows[i].image);
        if (!copy || !yyjson_mut_arr_append(array,copy)) { free(rows); yyjson_mut_doc_free(doc); return CB_INTERNAL; }
    }
    free(rows); out->json=yyjson_mut_write(doc,0,&out->length); yyjson_mut_doc_free(doc);
    if (!out->json) return CB_INTERNAL;
    out->sequence=s->core->writer.sequence; return CB_OK;
}
