#include "planner_internal.h"
#include "commit.h"
#include "canban/journal.h"
#include <stdlib.h>
#include <string.h>

static char *encode_changes(const cb_plan *plan,size_t *size)
{
    yyjson_mut_doc *doc=yyjson_mut_doc_new(NULL);
    if (!doc) return NULL;
    yyjson_mut_val *root=yyjson_mut_obj(doc),*array=yyjson_mut_arr(doc);
    int ok=root && array && yyjson_mut_obj_add_val(doc,root,"changes",array);
    for (size_t i=0;i<plan->domain->change_count && ok;++i) {
        const cb_planned_change *c=&plan->domain->changes[i];
        yyjson_mut_val *entry=yyjson_mut_obj(doc);
        yyjson_mut_val *image=c->is_delete?NULL:yyjson_mut_val_mut_copy(doc,c->image);
        ok=entry && yyjson_mut_obj_add_strcpy(doc,entry,"type",c->is_card?"card":"board") &&
            yyjson_mut_obj_add_strcpy(doc,entry,"action",c->is_delete?"delete":"put") &&
            yyjson_mut_obj_add_strcpy(doc,entry,"board_id",c->board_id) &&
            (!c->is_card || yyjson_mut_obj_add_strcpy(doc,entry,"card_id",c->card_id)) &&
            (c->is_delete || (image && yyjson_mut_obj_add_val(doc,entry,"image",image))) &&
            yyjson_mut_arr_append(array,entry);
    }
    char *payload=NULL;
    if (ok) { yyjson_mut_doc_set_root(doc,root); payload=yyjson_mut_write(doc,0,size); }
    yyjson_mut_doc_free(doc); return payload;
}

cb_plan_status cb_plan_prepare(const cb_store_core *store,cb_plan *plan)
{
    if (!store || !store->state || !plan || !plan->domain) return CB_PLAN_INVALID;
    if (plan->origin!=store || plan->base_sequence!=store->writer.sequence) return CB_PLAN_CONFLICT;
    if (plan->domain->no_op || plan->candidate) return CB_PLAN_OK;
    if (!plan->domain->images || !plan->domain->changes || !plan->domain->change_count) return CB_PLAN_INVALID;
    size_t size=0; char *payload=encode_changes(plan,&size);
    if (!payload) return CB_PLAN_NO_MEMORY;
    if (size>CB_JOURNAL_MAX_PAYLOAD) { free(payload); return CB_PLAN_TOO_LARGE; }
    cb_state *candidate=cb_state_clone(store->state);
    if (!candidate) { free(payload); return CB_PLAN_NO_MEMORY; }
    cb_state_status s=cb_state_apply_json(candidate,payload,size);
    if (s==CB_STATE_VALID) s=cb_state_validate_all(candidate);
    if (s!=CB_STATE_VALID) {
        cb_state_destroy(candidate); free(payload);
        return s==CB_STATE_NO_MEMORY?CB_PLAN_NO_MEMORY:CB_PLAN_INVALID;
    }
    plan->candidate=candidate; plan->payload=payload; plan->size=size;
    return CB_PLAN_OK;
}

typedef struct publication { cb_store_core *store; cb_plan *plan; } publication;
cb_plan_status cb_plan_writer_status(cb_writer_status status)
{
    switch (status) {
    case CB_WRITER_OK: return CB_PLAN_OK;
    case CB_WRITER_OUTCOME_UNKNOWN: return CB_PLAN_OUTCOME_UNKNOWN;
    case CB_WRITER_EXHAUSTED: return CB_PLAN_EXHAUSTED;
    case CB_WRITER_TOO_LARGE: return CB_PLAN_TOO_LARGE;
    case CB_WRITER_NO_MEMORY: return CB_PLAN_NO_MEMORY;
    case CB_WRITER_INVALID: return CB_PLAN_INVALID;
    case CB_WRITER_IO: return CB_PLAN_IO;
    }
    return CB_PLAN_IO;
}
static void publish(void *ctx,uint64_t seq)
{
    (void)seq; publication *p=ctx; cb_state *old=p->store->state;
    p->store->state=p->plan->candidate; p->plan->candidate=NULL; cb_state_destroy(old);
}
cb_plan_status cb_plan_execute(cb_store_core *store,cb_plan *plan,cb_plan_result *out)
{
    if (out) memset(out,0,sizeof(*out));
    if (!store || !plan || !out) return CB_PLAN_INVALID;
    cb_plan_status prepared_status=cb_plan_prepare(store,plan);
    if (prepared_status!=CB_PLAN_OK) return prepared_status;
    publication pub={store,plan}; cb_prepared_commit prepared={plan->payload,plan->size,plan->domain->no_op,publish,&pub};
    uint64_t sequence=0; cb_writer_status status=cb_commit_prepared(&store->writer,&prepared,&sequence);
    if (status!=CB_WRITER_OK) return cb_plan_writer_status(status);
    out->sequence=sequence; out->no_op=plan->domain->no_op; memcpy(out->primary_id,plan->domain->primary,33); return CB_PLAN_OK;
}
