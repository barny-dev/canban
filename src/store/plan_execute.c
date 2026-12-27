#include "planner_internal.h"
#include "commit.h"
#include <string.h>

typedef struct publication { cb_store_core *store; cb_plan *plan; } publication;
static void publish(void *ctx,uint64_t seq)
{
    (void)seq; publication *p=ctx; cb_state *old=p->store->state;
    p->store->state=p->plan->candidate; p->plan->candidate=NULL; cb_state_destroy(old);
}
cb_plan_status cb_plan_execute(cb_store_core *store,cb_plan *plan,cb_plan_result *out)
{
    if (out) memset(out,0,sizeof(*out));
    if (!store || !plan || !out || (!plan->no_op && !plan->candidate)) return CB_PLAN_INVALID;
    if (plan->origin!=store || plan->base_sequence!=store->writer.sequence) return CB_PLAN_CONFLICT;
    publication pub={store,plan}; cb_prepared_commit prepared={plan->payload,plan->size,plan->no_op,publish,&pub};
    uint64_t sequence=0; cb_writer_status status=cb_commit_prepared(&store->writer,&prepared,&sequence);
    if (status!=CB_WRITER_OK) return status==CB_WRITER_OUTCOME_UNKNOWN?CB_PLAN_OUTCOME_UNKNOWN:
        status==CB_WRITER_EXHAUSTED?CB_PLAN_EXHAUSTED:status==CB_WRITER_TOO_LARGE?CB_PLAN_TOO_LARGE:CB_PLAN_IO;
    out->sequence=sequence; out->no_op=plan->no_op; memcpy(out->primary_id,plan->primary,33); return CB_PLAN_OK;
}
