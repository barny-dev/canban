#include "canban/store.h"
#include "store_internal.h"
#include "sim_fs.h"
#include <yyjson.h>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdlib.h>
#include <string.h>
typedef struct context { unsigned seed; } context;
static cb_fs_status random_id(void *ctx,unsigned char *out,size_t n)
{ context *c=ctx; ++c->seed; memset(out,(int)(c->seed & 255),n); return CB_FS_OK; }
static cb_fs_status clock_now(void *ctx,char out[21])
{ (void)ctx; memcpy(out,"2026-12-27T00:00:00Z",21); return CB_FS_OK; }
static cb_fs_status monotonic(void *ctx,uint64_t *out) { (void)ctx; *out=0; return CB_FS_OK; }
#define SLICE(s) (cb_slice){s,sizeof(s)-1}
static void run(int mode)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    context ctx={0}; cb_store_options opts={random_id,&ctx,clock_now,NULL,monotonic,NULL}; cb_store *store=NULL;
    assert(cb_store_create(fs,&opts,&store)==CB_OK);
    cb_command command={0}; cb_commit_result result;
    command.kind=CB_BOARD_CREATE; command.as.board_create.prefix=SLICE("CB"); command.as.board_create.name=SLICE("Board"); command.as.board_create.description=SLICE("");
    assert(cb_store_execute(store,&command,&result)==CB_OK);
    char board[33],column[33]; memcpy(board,result.primary_id,33);
    yyjson_doc *doc=yyjson_read(result.primary_json,result.primary_length,0); assert(doc);
    memcpy(column,yyjson_get_str(yyjson_obj_get(yyjson_arr_get(yyjson_obj_get(yyjson_doc_get_root(doc),"columns"),0),"id")),33);
    yyjson_doc_free(doc); cb_commit_result_free(&result);
    memset(&command,0,sizeof(command)); command.kind=CB_CARD_CREATE; command.board_id=board;
    command.as.card_create.column_id=column; command.as.card_create.title=SLICE("Card"); command.as.card_create.description=SLICE("");
    char *large=NULL;
    if (mode==1) {
        large=malloc(70000); assert(large); memset(large,'x',70000);
        command.as.card_create.description=(cb_slice){large,70000}; cb_sim_fs_short_writes(sim,1024);
    } else if (mode==2) cb_sim_fs_fail_next_write_after_effect(sim);
    else cb_sim_fs_fail_next_flush_after_effect(sim);
    assert(cb_store_execute(store,&command,&result)==CB_OUTCOME_UNKNOWN);
    int present=1; uint64_t deadline=1;
    assert(cb_store_health(store)==CB_REOPEN_REQUIRED);
    assert(cb_store_maintenance_deadline(store,&present,&deadline)==CB_REOPEN_REQUIRED && !present && !deadline);
    if (mode==1) assert(cb_sim_fs_capacity_faults(sim)==1);
    else assert(!cb_sim_fs_after_effect_pending(sim) && cb_sim_fs_capacity_faults(sim)==0);
    assert(cb_store_execute(store,&command,&result)==CB_OUTCOME_UNKNOWN);
    free(large); cb_sim_fs_crash(sim); cb_store_abort(store->core); free(store); store=NULL;
    assert(cb_store_open(fs,&opts,&store)==CB_OK);
    cb_query q={0}; q.kind=CB_LIST_CARDS; cb_query_result qr;
    assert(cb_store_query(store,&q,&qr)==CB_OK && qr.sequence==(mode==0?2u:1u)); doc=yyjson_read(qr.json,qr.length,0); assert(doc);
    assert(yyjson_arr_size(yyjson_doc_get_root(doc))==(mode==0?1u:0u));
    if (mode==0) {
        yyjson_val *image=yyjson_arr_get(yyjson_doc_get_root(doc),0);
        assert(yyjson_equals_str(yyjson_obj_get(image,"title"),"Card") && yyjson_equals_str(yyjson_obj_get(image,"board_id"),board));
        assert(yyjson_equals_str(yyjson_obj_get(image,"column_id"),column));
        assert(yyjson_get_uint(yyjson_obj_get(image,"revision"))==1 && yyjson_get_uint(yyjson_obj_get(image,"number"))==1);
        assert(yyjson_get_uint(yyjson_obj_get(image,"position"))==1024);
    }
    yyjson_doc_free(doc); cb_query_result_free(&qr);
    memset(&command,0,sizeof(command)); command.kind=CB_CARD_CREATE; command.board_id=board;
    command.as.card_create.column_id=column; command.as.card_create.title=SLICE("Continued");
    command.as.card_create.description=SLICE("");
    assert(cb_store_execute(store,&command,&result)==CB_OK && !result.no_op && result.sequence==(mode==0?3u:2u));
    doc=yyjson_read(result.primary_json,result.primary_length,0); assert(doc);
    assert(yyjson_get_uint(yyjson_obj_get(yyjson_doc_get_root(doc),"number"))==(mode==0?2u:1u));
    yyjson_doc_free(doc); cb_commit_result_free(&result);
    cb_query_result expected_cards,expected_boards; q.kind=CB_LIST_CARDS;
    assert(cb_store_query(store,&q,&expected_cards)==CB_OK); q.kind=CB_LIST_BOARDS;
    assert(cb_store_query(store,&q,&expected_boards)==CB_OK && expected_boards.sequence==expected_cards.sequence);
    cb_sim_fs_crash(sim); cb_store_abort(store->core); free(store); store=NULL;
    assert(cb_store_open(fs,&opts,&store)==CB_OK);
    q.kind=CB_LIST_BOARDS; assert(cb_store_query(store,&q,&qr)==CB_OK && qr.sequence==expected_boards.sequence);
    assert(qr.length==expected_boards.length && !memcmp(qr.json,expected_boards.json,qr.length)); cb_query_result_free(&qr); cb_query_result_free(&expected_boards);
    q.kind=CB_LIST_CARDS;
    assert(cb_store_query(store,&q,&qr)==CB_OK); doc=yyjson_read(qr.json,qr.length,0); assert(doc);
    assert(qr.sequence==expected_cards.sequence && qr.length==expected_cards.length && !memcmp(qr.json,expected_cards.json,qr.length)); cb_query_result_free(&expected_cards);
    assert(yyjson_arr_size(yyjson_doc_get_root(doc))==(mode==0?2u:1u));
    yyjson_doc_free(doc); cb_query_result_free(&qr);
    assert(cb_store_close(store)==CB_OK); cb_sim_fs_destroy(sim);
}
int main(void) { run(0); run(1); run(2); return 0; }

