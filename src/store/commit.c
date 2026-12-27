#include "commit.h"
#include "change_codec.h"
#include "canban/journal.h"
static cb_change_status accept_change(void *ctx,const cb_change *change)
{ (void)ctx; (void)change; return CB_CHANGE_OK; }
cb_writer_status cb_commit_prepared(cb_journal_writer *writer,
                                     const cb_prepared_commit *plan,
                                     uint64_t *sequence)
{
    if (sequence) *sequence=0;
    if (!writer || !writer->fs || !plan || !sequence ||
        (plan->no_op!=0 && plan->no_op!=1)) return CB_WRITER_INVALID;
    if (writer->poisoned) return CB_WRITER_OUTCOME_UNKNOWN;
    if (plan->no_op) { *sequence=writer->sequence; return CB_WRITER_OK; }
    if (!plan->payload || !plan->payload_size || !plan->publish) return CB_WRITER_INVALID;
    if (plan->payload_size>CB_JOURNAL_MAX_PAYLOAD) return CB_WRITER_TOO_LARGE;
    cb_change_status valid=cb_changes_visit(plan->payload,plan->payload_size,accept_change,NULL);
    if (valid==CB_CHANGE_NO_MEMORY) return CB_WRITER_IO;
    if (valid!=CB_CHANGE_OK) return CB_WRITER_INVALID;
    cb_writer_status result=cb_writer_append(writer,plan->payload,plan->payload_size,sequence);
    if (result==CB_WRITER_OK) plan->publish(plan->publish_ctx,*sequence);
    return result;
}
