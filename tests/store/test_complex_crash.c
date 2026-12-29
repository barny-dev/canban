#include "canban/store.h"
#include "store_internal.h"
#include "sim_fs.h"
#include <yyjson.h>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
typedef struct context { unsigned seed; uint64_t now; unsigned ticks; } context;
static cb_fs_status random_id(void *ctx,unsigned char *out,size_t n)
{ context *c=ctx; ++c->seed; memset(out,(int)(c->seed & 255),n); return CB_FS_OK; }
static cb_fs_status clock_now(void *ctx,char out[21])
{ context *c=ctx; assert(c->ticks<60); (void)snprintf(out,21,"2026-12-27T00:00:%02uZ",c->ticks++); return CB_FS_OK; }
static cb_fs_status monotonic(void *ctx,uint64_t *out) { *out=((context *)ctx)->now; return CB_FS_OK; }
#define SLICE(s) (cb_slice){s,sizeof(s)-1}
static void crash_store(cb_sim_fs *sim,cb_store *s)
{ cb_sim_fs_crash(sim); cb_store_abort(s->core); free(s); }
static void create_card(cb_store *s,const char *board,const char *column,char out[33])
{
    cb_command command={0}; cb_commit_result result;
    command.kind=CB_CARD_CREATE; command.board_id=board;
    command.as.card_create.column_id=column; command.as.card_create.title=SLICE("Card"); command.as.card_create.description=SLICE("");
    assert(cb_store_execute(s,&command,&result)==CB_OK && result.maintenance_status==CB_OK);
    memcpy(out,result.primary_id,33); cb_commit_result_free(&result);
}
static char *capture(cb_store *store)
{
    cb_query q={0}; cb_query_result boards,cards; q.kind=CB_LIST_BOARDS;
    assert(cb_store_query(store,&q,&boards)==CB_OK); q.kind=CB_LIST_CARDS;
    assert(cb_store_query(store,&q,&cards)==CB_OK);
    assert(boards.sequence==cards.sequence);
    char seq[32]; int len=snprintf(seq,sizeof(seq),"%llu\n",(unsigned long long)boards.sequence); assert(len>0 && (size_t)len<sizeof(seq));
    size_t n=(size_t)len+boards.length+cards.length+2; char *out=malloc(n); assert(out);
    memcpy(out,seq,(size_t)len); memcpy(out+len,boards.json,boards.length); out[len+boards.length]='\n';
    memcpy(out+len+boards.length+1,cards.json,cards.length); out[n-1]='\0';
    cb_query_result_free(&boards); cb_query_result_free(&cards); return out;
}
static yyjson_val *by_id(yyjson_val *array,const char *id)
{
    size_t i,max; yyjson_val *v;
    yyjson_arr_foreach(array,i,max,v) if (yyjson_equals_str(yyjson_obj_get(v,"id"),id)) return v;
    return NULL;
}
static void check_setup(cb_store *s,int kind,const char *board,const char *column,char ids[13][33])
{
    cb_query q={0}; cb_query_result r; q.kind=CB_LIST_BOARDS; assert(cb_store_query(s,&q,&r)==CB_OK);
    assert(r.sequence==(kind==2?24u:3u)); yyjson_doc *d=yyjson_read(r.json,r.length,0); assert(d);
    yyjson_val *b=by_id(yyjson_doc_get_root(d),board); assert(b);
    assert(yyjson_equals_str(yyjson_obj_get(b,"name"),"Board"));
    assert(yyjson_get_uint(yyjson_obj_get(b,"revision"))==(kind==2?14u:3u));
    assert(yyjson_get_uint(yyjson_obj_get(b,"next_card_number"))==(kind==2?14u:3u));
    yyjson_doc_free(d); cb_query_result_free(&r);
    q.kind=CB_LIST_CARDS; assert(cb_store_query(s,&q,&r)==CB_OK); d=yyjson_read(r.json,r.length,0); assert(d);
    yyjson_val *a=yyjson_doc_get_root(d); size_t count=kind==2?13u:2u; assert(yyjson_arr_size(a)==count);
    for (size_t i=0;i<count;++i) {
        yyjson_val *c=by_id(a,ids[i]); assert(c);
        assert(yyjson_equals_str(yyjson_obj_get(c,"board_id"),board));
        assert(yyjson_equals_str(yyjson_obj_get(c,"column_id"),column));
        assert(yyjson_equals_str(yyjson_obj_get(c,"title"),"Card"));
        assert(yyjson_get_uint(yyjson_obj_get(c,"number"))==i+1);
        assert(yyjson_get_uint(yyjson_obj_get(c,"revision"))==((kind==2 && i>=2 && i<12)?2u:1u));
    }
    if (kind==2) {
        uint64_t previous=yyjson_get_uint(yyjson_obj_get(by_id(a,ids[11]),"position"));
        uint64_t anchor=yyjson_get_uint(yyjson_obj_get(by_id(a,ids[1]),"position"));
        assert(previous+1==anchor);
    }
    yyjson_doc_free(d); cb_query_result_free(&r);
}
static void check_rebalance(cb_store *s,const char *board,char ids[13][33],const char *before)
{
    cb_query q={0}; cb_query_result r; q.kind=CB_LIST_BOARDS; assert(cb_store_query(s,&q,&r)==CB_OK && r.sequence==25);
    yyjson_doc *d=yyjson_read(r.json,r.length,0); assert(d); yyjson_val *b=by_id(yyjson_doc_get_root(d),board);
    assert(b && yyjson_get_uint(yyjson_obj_get(b,"revision"))==14); yyjson_doc_free(d); cb_query_result_free(&r);
    const char *json=strchr(before,'\n'); assert(json); json=strchr(json+1,'\n'); assert(json);
    yyjson_doc *old=yyjson_read(json+1,strlen(json+1),0); assert(old);
    q.kind=CB_LIST_CARDS; assert(cb_store_query(s,&q,&r)==CB_OK && r.sequence==25);
    d=yyjson_read(r.json,r.length,0); assert(d); yyjson_val *a=yyjson_doc_get_root(d),*prev=yyjson_doc_get_root(old);
    assert(yyjson_arr_size(a)==13);
    for (size_t i=0;i<13;++i) {
        yyjson_val *c=yyjson_arr_get(a,i); const char *id=yyjson_get_str(yyjson_obj_get(c,"id"));
        size_t expected=i==0?0:(i==12?1:(i==11?12:i+1)); assert(!strcmp(id,ids[expected]));
        yyjson_val *p=by_id(prev,id); assert(p);
        uint64_t position=(i+1)*1024,old_position=yyjson_get_uint(yyjson_obj_get(p,"position"));
        assert(yyjson_get_uint(yyjson_obj_get(c,"position"))==position);
        assert(yyjson_get_uint(yyjson_obj_get(c,"revision"))==yyjson_get_uint(yyjson_obj_get(p,"revision"))+(position!=old_position));
        const char *old_time=yyjson_get_str(yyjson_obj_get(p,"updated_at")),*new_time=yyjson_get_str(yyjson_obj_get(c,"updated_at"));
        assert(old_time && new_time && ((position!=old_position)?strcmp(new_time,old_time)>0:!strcmp(new_time,old_time)));
    }
    yyjson_doc_free(old); yyjson_doc_free(d); cb_query_result_free(&r);
}
static void check_delete(cb_store *s,int kind,const char *board,const char *destination,char ids[13][33])
{
    cb_query q={0}; cb_query_result r; q.kind=CB_LIST_BOARDS;
    assert(cb_store_query(s,&q,&r)==CB_OK && r.sequence==4);
    yyjson_doc *d=yyjson_read(r.json,r.length,0); assert(d); yyjson_val *a=yyjson_doc_get_root(d);
    assert(yyjson_arr_size(a)==(kind==0?0u:1u));
    if (kind==1) {
        yyjson_val *b=by_id(a,board); assert(b && yyjson_get_uint(yyjson_obj_get(b,"revision"))==4);
        assert(yyjson_get_uint(yyjson_obj_get(b,"next_card_number"))==3);
    }
    yyjson_doc_free(d); cb_query_result_free(&r); q.kind=CB_LIST_CARDS;
    assert(cb_store_query(s,&q,&r)==CB_OK && r.sequence==4); d=yyjson_read(r.json,r.length,0); assert(d); a=yyjson_doc_get_root(d);
    assert(yyjson_arr_size(a)==(kind==0?0u:2u));
    if (kind==1) for (size_t i=0;i<2;++i) {
        yyjson_val *c=by_id(a,ids[i]); assert(c && yyjson_equals_str(yyjson_obj_get(c,"board_id"),board));
        assert(yyjson_equals_str(yyjson_obj_get(c,"column_id"),destination));
        assert(yyjson_equals_str(yyjson_obj_get(c,"title"),"Card"));
        assert(yyjson_get_uint(yyjson_obj_get(c,"number"))==i+1);
        assert(yyjson_get_uint(yyjson_obj_get(c,"position"))==(i+1)*1024);
        assert(yyjson_get_uint(yyjson_obj_get(c,"revision"))==2);
    }
    yyjson_doc_free(d); cb_query_result_free(&r);
}
static size_t test_run(size_t failure,int kind,const char *expected,char **capture_expected)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    context ctx={0,0,0}; cb_store_options opts={random_id,&ctx,clock_now,&ctx,monotonic,&ctx}; cb_store *store=NULL;
    assert(cb_store_create(fs,&opts,&store)==CB_OK);
    cb_command command={0}; cb_commit_result result;
    command.kind=CB_BOARD_CREATE; command.as.board_create.prefix=SLICE("CB"); command.as.board_create.name=SLICE("Board"); command.as.board_create.description=SLICE("");
    assert(cb_store_execute(store,&command,&result)==CB_OK);
    char board[33],first[33],second[33],ids[13][33]; memcpy(board,result.primary_id,33);
    yyjson_doc *doc=yyjson_read(result.primary_json,result.primary_length,0); assert(doc);
    yyjson_val *cols=yyjson_obj_get(yyjson_doc_get_root(doc),"columns");
    memcpy(first,yyjson_get_str(yyjson_obj_get(yyjson_arr_get(cols,0),"id")),33);
    memcpy(second,yyjson_get_str(yyjson_obj_get(yyjson_arr_get(cols,1),"id")),33);
    yyjson_doc_free(doc); cb_commit_result_free(&result);
    size_t count=kind==2?13:2;
    for (size_t i=0;i<count;++i) create_card(store,board,first,ids[i]);
    if (kind==2) for (size_t i=2;i<12;++i) {
        memset(&command,0,sizeof(command)); command.kind=CB_CARD_MOVE; command.entity_id=ids[i];
        command.expected=(cb_expected_revision){1,1}; command.as.card_move.destination=first; command.as.card_move.anchor.before=ids[1];
        assert(cb_store_execute(store,&command,&result)==CB_OK && !result.no_op); cb_commit_result_free(&result);
    }
    memset(&command,0,sizeof(command));
    if (kind==0) { command.kind=CB_BOARD_DELETE; command.board_id=board; command.expected=(cb_expected_revision){1,3}; }
    else if (kind==1) { command.kind=CB_COLUMN_DELETE; command.board_id=board; command.entity_id=first; command.expected=(cb_expected_revision){1,3}; command.as.column_delete.destination=second; }
    else { command.kind=CB_CARD_MOVE; command.entity_id=ids[12]; command.expected=(cb_expected_revision){1,1}; command.as.card_move.destination=first; command.as.card_move.anchor.before=ids[1]; }
    check_setup(store,kind,board,first,ids); char *before=capture(store);
    cb_sim_fs_short_writes(sim,64); cb_sim_fs_fail_after(sim,failure);
    if (failure) cb_sim_fs_interrupt_at_fault(sim);
    cb_status status=cb_store_execute(store,&command,&result); size_t calls=cb_sim_fs_calls(sim);
    if (failure) assert(!cb_sim_fs_fault_pending(sim));
    if (!failure) {
        assert(status==CB_OK && !result.no_op && result.sequence==(kind==2?25u:4u));
        if (kind==2) check_rebalance(store,board,ids,before); else check_delete(store,kind,board,second,ids);
        *capture_expected=capture(store);
    }
    if (status==CB_OK) cb_commit_result_free(&result);
    crash_store(sim,store); store=NULL; assert(cb_store_open(fs,&opts,&store)==CB_OK);
    char *after=capture(store);
    const char *committed=expected?expected:*capture_expected;
    assert(committed && (!strcmp(after,before) || !strcmp(after,committed)));
    if (status==CB_OK) assert(!strcmp(after,committed));
    unsigned long long recovered_sequence=strtoull(after,NULL,10);
    free(before); free(after);
    cb_query q={0}; cb_query_result qr; q.kind=CB_LIST_CARDS;
    assert(cb_store_query(store,&q,&qr)==CB_OK); doc=yyjson_read(qr.json,qr.length,0); assert(doc);
    yyjson_val *array=yyjson_doc_get_root(doc); size_t remaining=yyjson_arr_size(array);
    if (kind==0) assert(remaining==0 || remaining==2); else assert(remaining==count);
    if (status==CB_OK && kind==0) assert(remaining==0);
    if (kind==1) {
        const char *c0=yyjson_get_str(yyjson_obj_get(yyjson_arr_get(array,0),"column_id"));
        const char *c1=yyjson_get_str(yyjson_obj_get(yyjson_arr_get(array,1),"column_id"));
        assert(!strcmp(c0,c1) && (!strcmp(c0,first) || !strcmp(c0,second)));
        if (status==CB_OK) assert(!strcmp(c0,second));
    }
    if (kind==2 && status==CB_OK) {
        yyjson_val *last_before=yyjson_arr_get(array,11),*anchor=yyjson_arr_get(array,12);
        assert(yyjson_equals_str(yyjson_obj_get(last_before,"id"),ids[12]));
        assert(yyjson_equals_str(yyjson_obj_get(anchor,"id"),ids[1]));
    }
    yyjson_doc_free(doc); cb_query_result_free(&qr);
    /* Recovery must allow another acknowledged mutation and another crash. */
    memset(&command,0,sizeof(command)); command.kind=CB_BOARD_CREATE;
    command.as.board_create.prefix=SLICE("NX"); command.as.board_create.name=SLICE("Next");
    command.as.board_create.description=SLICE("");
    assert(cb_store_execute(store,&command,&result)==CB_OK && !result.no_op && result.sequence==recovered_sequence+1);
    char next_board[33]; memcpy(next_board,result.primary_id,33); cb_commit_result_free(&result);
    char *continued=capture(store);
    crash_store(sim,store); store=NULL; assert(cb_store_open(fs,&opts,&store)==CB_OK);
    after=capture(store); assert(!strcmp(after,continued)); free(after); free(continued);
    memset(&q,0,sizeof(q)); q.kind=CB_GET_BOARD; q.id=next_board;
    assert(cb_store_query(store,&q,&qr)==CB_OK); cb_query_result_free(&qr);
    assert(cb_store_close(store)==CB_OK); cb_sim_fs_destroy(sim); return calls;
}
int main(void)
{
    for (int kind=0;kind<3;++kind) {
        char *expected=NULL; size_t calls=test_run(0,kind,NULL,&expected);
        for (size_t i=1;i<=calls;++i) (void)test_run(i,kind,expected,NULL);
        free(expected);
    }
    return 0;
}

