#include "canban/store.h"
#include "store_internal.h"
#include "sim_fs.h"
#include "snapshot.h"
#include "manifest.h"
#include "canban/journal.h"
#include <yyjson.h>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
typedef struct test_context { unsigned seed; uint64_t now; } test_context;
static cb_fs_status random_id(void *ctx,unsigned char *out,size_t n)
{ test_context *c=ctx; ++c->seed; memset(out,(int)(c->seed & 255),n); return CB_FS_OK; }
static cb_fs_status clock_now(void *ctx,char out[21])
{ (void)ctx; memcpy(out,"2026-12-27T00:00:00Z",21); return CB_FS_OK; }
static cb_fs_status monotonic(void *ctx,uint64_t *out) { *out=((test_context *)ctx)->now; return CB_FS_OK; }
#define SLICE(s) (cb_slice){s,sizeof(s)-1}
typedef struct entry_check { const char *name; int found; } entry_check;
static cb_fs_status find_entry(void *ctx,const char *name,cb_fs_entry_type type)
{ (void)type; entry_check *check=ctx; if (!strcmp(check->name,name)) check->found=1; return CB_FS_OK; }
static cb_fs_status (*checkpoint_replace)(void *,const char *,const char *);
static cb_fs_status (*checkpoint_unlink)(void *,const char *);
static cb_fs_status (*trace_unlink_next)(void *,const char *),(*trace_rmdir_next)(void *,const char *),(*trace_sync_next)(void *,const char *),(*trace_replace_next)(void *,const char *,const char *);
static cb_fs_status (*rotation_sync_next)(void *,const char *);
static int rotation_synced;
static cb_fs_status rotation_sync(void *ctx,const char *path)
{ cb_fs_status s=rotation_sync_next(ctx,path); if (s==CB_FS_OK && !strcmp(path,"journal")) rotation_synced=1; return s; }
static char trace_card[160],trace_cards_dir[96],trace_board[128],trace_board_dir[80];
static unsigned trace_seen;
enum { CARD_UNLINK=1u,CARD_SYNC=2u,BOARD_UNLINK=4u,CARDS_RMDIR=8u,BOARD_SYNC=16u,BOARD_RMDIR=32u,BOARDS_SYNC=64u,MANIFEST_REPLACE=128u,ROOT_SYNC=256u,JOURNAL_UNLINK=512u,JOURNAL_SYNC=1024u };
static cb_fs_status trace_unlink(void *ctx,const char *path)
{
    cb_fs_status s=trace_unlink_next(ctx,path); if (s==CB_FS_OK) {
        if (!strcmp(path,trace_card)) trace_seen|=CARD_UNLINK;
        else if (!strcmp(path,trace_board)) trace_seen|=BOARD_UNLINK;
        else if (!strcmp(path,"journal/000000000001.log")) trace_seen|=JOURNAL_UNLINK;
    } return s;
}
static cb_fs_status trace_rmdir(void *ctx,const char *path)
{
    cb_fs_status s=trace_rmdir_next(ctx,path); if (s==CB_FS_OK) {
        if (!strcmp(path,trace_cards_dir)) trace_seen|=CARDS_RMDIR;
        else if (!strcmp(path,trace_board_dir)) trace_seen|=BOARD_RMDIR;
    } return s;
}
static cb_fs_status trace_sync(void *ctx,const char *path)
{
    cb_fs_status s=trace_sync_next(ctx,path); if (s==CB_FS_OK) {
        if (!strcmp(path,trace_cards_dir) && (trace_seen&CARD_UNLINK)) trace_seen|=CARD_SYNC;
        if (!strcmp(path,trace_board_dir) && (trace_seen&CARDS_RMDIR)) trace_seen|=BOARD_SYNC;
        if (!strcmp(path,"boards") && (trace_seen&BOARD_RMDIR)) trace_seen|=BOARDS_SYNC;
        if (!*path && (trace_seen&MANIFEST_REPLACE)) trace_seen|=ROOT_SYNC;
        if (!strcmp(path,"journal") && (trace_seen&JOURNAL_UNLINK)) trace_seen|=JOURNAL_SYNC;
    } return s;
}
static cb_fs_status trace_replace(void *ctx,const char *from,const char *to)
{
    cb_fs_status s=trace_replace_next(ctx,from,to); if (s==CB_FS_OK && !strcmp(to,"database.json")) trace_seen|=MANIFEST_REPLACE;
    return s;
}
static const char *checkpoint_card_path,*checkpoint_old_path;
static int checkpoint_card_written,checkpoint_failed,checkpoint_fail_delete;
static cb_fs_status interrupt_replace(void *ctx,const char *from,const char *to)
{
    if (!strcmp(to,"database.json") && !checkpoint_fail_delete && checkpoint_card_written) {
        checkpoint_failed=1; return CB_FS_IO;
    }
    cb_fs_status status=checkpoint_replace(ctx,from,to);
    if (status==CB_FS_OK && !strcmp(to,checkpoint_card_path)) checkpoint_card_written=1;
    return status;
}
static cb_fs_status interrupt_unlink(void *ctx,const char *path)
{
    if (checkpoint_fail_delete && checkpoint_card_written && !strcmp(path,checkpoint_old_path)) {
        checkpoint_failed=1; return CB_FS_IO;
    }
    return checkpoint_unlink(ctx,path);
}
static void crash_store(cb_sim_fs *sim,cb_store *s)
{ cb_sim_fs_crash(sim); cb_store_abort(s->core); free(s); }
static char *capture(cb_store *s)
{
    cb_query q={0}; cb_query_result boards,cards; q.kind=CB_LIST_BOARDS;
    assert(cb_store_query(s,&q,&boards)==CB_OK); q.kind=CB_LIST_CARDS;
    assert(cb_store_query(s,&q,&cards)==CB_OK && cards.sequence==boards.sequence);
    char seq[32]; int k=snprintf(seq,sizeof(seq),"%llu\n",(unsigned long long)boards.sequence); assert(k>0 && (size_t)k<sizeof(seq));
    size_t n=(size_t)k+boards.length+cards.length+2; char *out=malloc(n); assert(out);
    memcpy(out,seq,(size_t)k); memcpy(out+k,boards.json,boards.length); out[k+boards.length]='\n';
    memcpy(out+k+boards.length+1,cards.json,cards.length); out[n-1]=0;
    cb_query_result_free(&boards); cb_query_result_free(&cards); return out;
}
static void check_board(cb_store *s,const char *id,uint64_t sequence,uint64_t next,uint64_t revision)
{
    cb_query q={0}; cb_query_result r; q.kind=CB_GET_BOARD; q.id=id;
    assert(cb_store_query(s,&q,&r)==CB_OK && r.sequence==sequence);
    yyjson_doc *d=yyjson_read(r.json,r.length,0); assert(d); yyjson_val *v=yyjson_doc_get_root(d);
    assert(yyjson_equals_str(yyjson_obj_get(v,"id"),id));
    assert(yyjson_get_uint(yyjson_obj_get(v,"next_card_number"))==next && yyjson_get_uint(yyjson_obj_get(v,"revision"))==revision);
    yyjson_doc_free(d); cb_query_result_free(&r);
}
static void check_card(cb_store *s,const char *id,const char *board,const char *column,const char *title,uint64_t sequence)
{
    cb_query q={0}; cb_query_result r; q.kind=CB_GET_CARD; q.id=id;
    assert(cb_store_query(s,&q,&r)==CB_OK && r.sequence==sequence);
    yyjson_doc *d=yyjson_read(r.json,r.length,0); assert(d); yyjson_val *v=yyjson_doc_get_root(d);
    assert(yyjson_equals_str(yyjson_obj_get(v,"id"),id) && yyjson_equals_str(yyjson_obj_get(v,"board_id"),board));
    assert(yyjson_equals_str(yyjson_obj_get(v,"column_id"),column) && yyjson_equals_str(yyjson_obj_get(v,"title"),title));
    assert(yyjson_get_uint(yyjson_obj_get(v,"number"))==1 && yyjson_get_uint(yyjson_obj_get(v,"revision"))==1 && yyjson_get_uint(yyjson_obj_get(v,"position"))==1024);
    yyjson_doc_free(d); cb_query_result_free(&r);
}
static void repeated_materialization(void)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    test_context ctx={0,0}; cb_store_options opts={random_id,&ctx,clock_now,NULL,monotonic,&ctx}; cb_store *store=NULL;
    assert(cb_store_create(fs,&opts,&store)==CB_OK);
    cb_command command={0}; cb_commit_result result; command.kind=CB_BOARD_CREATE;
    command.as.board_create.prefix=SLICE("AA"); command.as.board_create.name=SLICE("Board"); command.as.board_create.description=SLICE("");
    assert(cb_store_execute(store,&command,&result)==CB_OK); char board[33],column[33]; memcpy(board,result.primary_id,33);
    yyjson_doc *doc=yyjson_read(result.primary_json,result.primary_length,0); assert(doc);
    memcpy(column,yyjson_get_str(yyjson_obj_get(yyjson_arr_get(yyjson_obj_get(yyjson_doc_get_root(doc),"columns"),0),"id")),33);
    yyjson_doc_free(doc); cb_commit_result_free(&result); assert(cb_store_checkpoint(store)==CB_OK);
    for (size_t i=0;i<2;++i) {
        memset(&command,0,sizeof(command)); command.kind=CB_CARD_CREATE; command.board_id=board;
        command.as.card_create.column_id=column; command.as.card_create.title=SLICE("Card"); command.as.card_create.description=SLICE("");
        assert(cb_store_execute(store,&command,&result)==CB_OK); char card[33]; memcpy(card,result.primary_id,33);
        doc=yyjson_read(result.primary_json,result.primary_length,0); assert(doc);
        assert(yyjson_get_uint(yyjson_obj_get(yyjson_doc_get_root(doc),"number"))==i+1);
        yyjson_doc_free(doc); cb_commit_result_free(&result); assert(cb_store_checkpoint(store)==CB_OK);
        memset(&command,0,sizeof(command)); command.kind=CB_CARD_DELETE; command.entity_id=card;
        assert(cb_store_execute(store,&command,&result)==CB_OK); cb_commit_result_free(&result);
        assert(cb_store_checkpoint(store)==CB_OK); crash_store(sim,store); store=NULL;
        assert(cb_store_open(fs,&opts,&store)==CB_OK);
        cb_query q={0}; cb_query_result qr; q.kind=CB_LIST_CARDS;
        assert(cb_store_query(store,&q,&qr)==CB_OK); doc=yyjson_read(qr.json,qr.length,0); assert(doc);
        assert(yyjson_arr_size(yyjson_doc_get_root(doc))==0);
        yyjson_doc_free(doc); cb_query_result_free(&qr);
    }
    memset(&command,0,sizeof(command)); command.kind=CB_BOARD_DELETE; command.board_id=board;
    assert(cb_store_execute(store,&command,&result)==CB_OK); cb_commit_result_free(&result);
    assert(cb_store_checkpoint(store)==CB_OK); crash_store(sim,store); store=NULL;
    assert(cb_store_open(fs,&opts,&store)==CB_OK); cb_query q={0}; cb_query_result qr; q.kind=CB_LIST_BOARDS;
    assert(cb_store_query(store,&q,&qr)==CB_OK); doc=yyjson_read(qr.json,qr.length,0); assert(doc);
    assert(yyjson_arr_size(yyjson_doc_get_root(doc))==0); yyjson_doc_free(doc); cb_query_result_free(&qr);
    assert(cb_store_close(store)==CB_OK); cb_sim_fs_destroy(sim);
}
static void reused_card_id(int checkpoint_old_card)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    test_context ctx={0,0}; cb_store_options opts={random_id,&ctx,clock_now,NULL,monotonic,&ctx}; cb_store *store=NULL;
    assert(cb_store_create(fs,&opts,&store)==CB_OK);
    cb_command command={0}; cb_commit_result result; char boards[2][33],columns[2][33],card[33];
    for (size_t i=0;i<2;++i) {
        memset(&command,0,sizeof(command)); command.kind=CB_BOARD_CREATE;
        command.as.board_create.prefix=i?SLICE("BB"):SLICE("AA"); command.as.board_create.name=SLICE("Board"); command.as.board_create.description=SLICE("");
        assert(cb_store_execute(store,&command,&result)==CB_OK); memcpy(boards[i],result.primary_id,33);
        yyjson_doc *doc=yyjson_read(result.primary_json,result.primary_length,0); assert(doc);
        memcpy(columns[i],yyjson_get_str(yyjson_obj_get(yyjson_arr_get(yyjson_obj_get(yyjson_doc_get_root(doc),"columns"),0),"id")),33);
        yyjson_doc_free(doc); cb_commit_result_free(&result);
    }
    if (!checkpoint_old_card) assert(cb_store_checkpoint(store)==CB_OK);
    unsigned card_seed=ctx.seed;
    memset(&command,0,sizeof(command)); command.kind=CB_CARD_CREATE; command.board_id=boards[0];
    command.as.card_create.column_id=columns[0]; command.as.card_create.title=SLICE("Card"); command.as.card_create.description=SLICE("");
    assert(cb_store_execute(store,&command,&result)==CB_OK); memcpy(card,result.primary_id,33);
    size_t old_size=result.primary_length; char *old_image=malloc(old_size); assert(old_image);
    memcpy(old_image,result.primary_json,old_size); cb_commit_result_free(&result);
    if (checkpoint_old_card) assert(cb_store_checkpoint(store)==CB_OK);
    memset(&command,0,sizeof(command)); command.kind=CB_CARD_DELETE; command.board_id=boards[0]; command.entity_id=card;
    assert(cb_store_execute(store,&command,&result)==CB_OK); cb_commit_result_free(&result);
    ctx.seed=card_seed;
    memset(&command,0,sizeof(command)); command.kind=CB_CARD_CREATE; command.board_id=boards[1];
    command.as.card_create.column_id=columns[1]; command.as.card_create.title=SLICE("Reused"); command.as.card_create.description=SLICE("");
    assert(cb_store_execute(store,&command,&result)==CB_OK && !strcmp(result.primary_id,card) && result.sequence==5);
    yyjson_doc *replacement=yyjson_read(result.primary_json,result.primary_length,0); assert(replacement);
    char *expected=capture(store);
    check_board(store,boards[0],5,2,2); check_board(store,boards[1],5,2,2); check_card(store,card,boards[1],columns[1],"Reused",5);
    char dir[96],tmp[160],path[160],old_path[160];
    (void)snprintf(dir,sizeof(dir),"boards/%s/cards",boards[1]);
    (void)snprintf(tmp,sizeof(tmp),"%s/.canban-tmp-00000000000000000000000000000001",dir);
    (void)snprintf(path,sizeof(path),"%s/%s.json",dir,card);
    (void)snprintf(old_path,sizeof(old_path),"boards/%s/cards/%s.json",boards[0],card);
    cb_commit_result_free(&result);
    checkpoint_replace=fs->replace; checkpoint_unlink=fs->unlink;
    checkpoint_card_path=path; checkpoint_old_path=old_path;
    checkpoint_card_written=0; checkpoint_failed=0; checkpoint_fail_delete=checkpoint_old_card;
    fs->replace=interrupt_replace; fs->unlink=interrupt_unlink;
    assert(cb_store_checkpoint(store)==CB_IO_ERROR && checkpoint_card_written && checkpoint_failed);
    fs->replace=checkpoint_replace; fs->unlink=checkpoint_unlink;
    crash_store(sim,store); store=NULL;
    cb_fs_handle h; size_t n; char bytes[4096]; cb_manifest manifest={0};
    assert(fs->open(fs->ctx,"database.json",CB_FS_READ,&h)==CB_FS_OK);
    assert(fs->read(fs->ctx,h,bytes,sizeof(bytes),&n)==CB_FS_OK && cb_manifest_decode(bytes,n,&manifest)==CB_MANIFEST_OK);
    assert(manifest.checkpoint_sequence==(checkpoint_old_card?3u:2u)); assert(fs->close(fs->ctx,h)==CB_FS_OK);
    assert(fs->open(fs->ctx,path,CB_FS_READ,&h)==CB_FS_OK);
    assert(fs->read(fs->ctx,h,bytes,sizeof(bytes),&n)==CB_FS_OK); assert(fs->close(fs->ctx,h)==CB_FS_OK);
    yyjson_doc *disk=yyjson_read(bytes,n,0); assert(disk && yyjson_equals(yyjson_doc_get_root(disk),yyjson_doc_get_root(replacement)));
    yyjson_doc_free(disk); yyjson_doc_free(replacement);
    cb_fs_status old_present=fs->open(fs->ctx,old_path,CB_FS_READ,&h);
    assert(old_present==(checkpoint_old_card?CB_FS_OK:CB_FS_NOT_FOUND));
    if (old_present==CB_FS_OK) assert(fs->close(fs->ctx,h)==CB_FS_OK);
    assert(cb_store_open(fs,&opts,&store)==CB_OK);
    char *recovered=capture(store); assert(!strcmp(recovered,expected)); free(recovered);
    cb_query q={0}; cb_query_result qr; q.kind=CB_GET_CARD; q.id=card;
    assert(cb_store_query(store,&q,&qr)==CB_OK && qr.sequence==5);
    yyjson_doc *doc=yyjson_read(qr.json,qr.length,0); assert(doc);
    assert(!strcmp(yyjson_get_str(yyjson_obj_get(yyjson_doc_get_root(doc),"board_id")),boards[1]));
    yyjson_doc_free(doc); cb_query_result_free(&qr);
    assert(cb_store_checkpoint(store)==CB_OK); crash_store(sim,store); store=NULL;
    assert(fs->open(fs->ctx,old_path,CB_FS_READ,&h)==CB_FS_NOT_FOUND);
    assert(fs->open(fs->ctx,path,CB_FS_READ,&h)==CB_FS_OK && fs->close(fs->ctx,h)==CB_FS_OK);
    assert(cb_store_open(fs,&opts,&store)==CB_OK); recovered=capture(store); assert(!strcmp(recovered,expected)); free(recovered); free(expected);
    check_board(store,boards[0],5,2,2); check_board(store,boards[1],5,2,2); check_card(store,card,boards[1],columns[1],"Reused",5);
    assert(cb_store_query(store,&q,&qr)==CB_OK && qr.sequence==5);
    cb_query_result_free(&qr); assert(cb_store_close(store)==CB_OK); store=NULL;
    /* If both cards remain after replay, committed logical uniqueness wins. */
    (void)snprintf(dir,sizeof(dir),"boards/%s/cards",boards[0]);
    (void)snprintf(tmp,sizeof(tmp),"%s/.canban-tmp-00000000000000000000000000000001",dir);
    assert(cb_snapshot_write(fs,dir,tmp,old_path,old_image,old_size)==CB_FS_OK); free(old_image);
    assert(cb_store_open(fs,&opts,&store)==CB_CORRUPT && !store);
    assert(cb_snapshot_remove(fs,dir,old_path)==CB_FS_OK);
    assert(cb_store_open(fs,&opts,&store)==CB_OK); assert(cb_store_close(store)==CB_OK);
    cb_sim_fs_destroy(sim);
}
static size_t deletion_checkpoint(size_t failure)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    test_context ctx={0,0}; cb_store_options opts={random_id,&ctx,clock_now,NULL,monotonic,&ctx}; cb_store *store=NULL;
    assert(cb_store_create(fs,&opts,&store)==CB_OK);
    char boards[2][33],cols[2][33],cards[3][33]; cb_command cmd={0}; cb_commit_result result;
    for (size_t i=0;i<2;++i) {
        memset(&cmd,0,sizeof(cmd)); cmd.kind=CB_BOARD_CREATE;
        cmd.as.board_create.prefix=i?SLICE("BB"):SLICE("AA"); cmd.as.board_create.name=SLICE("Board"); cmd.as.board_create.description=SLICE("");
        assert(cb_store_execute(store,&cmd,&result)==CB_OK); memcpy(boards[i],result.primary_id,33);
        yyjson_doc *d=yyjson_read(result.primary_json,result.primary_length,0); assert(d);
        yyjson_val *array=yyjson_obj_get(yyjson_doc_get_root(d),"columns");
        memcpy(cols[i],yyjson_get_str(yyjson_obj_get(yyjson_arr_get(array,0),"id")),33);
        yyjson_doc_free(d); cb_commit_result_free(&result);
        for (size_t j=0;j<(i?1u:2u);++j) {
            memset(&cmd,0,sizeof(cmd)); cmd.kind=CB_CARD_CREATE; cmd.board_id=boards[i];
            cmd.as.card_create.column_id=cols[i]; cmd.as.card_create.title=i?SLICE("Survivor"):SLICE("Deleted"); cmd.as.card_create.description=SLICE("");
            assert(cb_store_execute(store,&cmd,&result)==CB_OK); memcpy(cards[i?2:j],result.primary_id,33); cb_commit_result_free(&result);
        }
    }
    assert(store->core->writer.sequence==5);
    check_board(store,boards[1],5,2,2); check_card(store,cards[2],boards[1],cols[1],"Survivor",5);
    cb_query survivor_q={0}; cb_query_result survivor_board,survivor_card; survivor_q.kind=CB_GET_BOARD; survivor_q.id=boards[1];
    assert(cb_store_query(store,&survivor_q,&survivor_board)==CB_OK); survivor_q.kind=CB_GET_CARD; survivor_q.id=cards[2];
    assert(cb_store_query(store,&survivor_q,&survivor_card)==CB_OK);
    assert(strstr(survivor_card.json,"Survivor") && strstr(survivor_card.json,boards[1]) && strstr(survivor_card.json,cols[1]));
    assert(cb_store_checkpoint(store)==CB_OK);
    store->core->writer.size=16u*1024u*1024u;
    memset(&cmd,0,sizeof(cmd)); cmd.kind=CB_CARD_DELETE; cmd.entity_id=cards[0];
    assert(cb_store_execute(store,&cmd,&result)==CB_OK && result.sequence==6 && store->core->writer.segment==2); cb_commit_result_free(&result);
    memset(&cmd,0,sizeof(cmd)); cmd.kind=CB_BOARD_DELETE; cmd.board_id=boards[0];
    assert(cb_store_execute(store,&cmd,&result)==CB_OK && result.sequence==7); cb_commit_result_free(&result);
    char *expected=capture(store); assert(!strncmp(expected,"7\n",2));
    cb_query_result unchanged; survivor_q.kind=CB_GET_BOARD; survivor_q.id=boards[1]; assert(cb_store_query(store,&survivor_q,&unchanged)==CB_OK);
    assert(unchanged.length==survivor_board.length && !memcmp(unchanged.json,survivor_board.json,unchanged.length)); cb_query_result_free(&unchanged); cb_query_result_free(&survivor_board);
    survivor_q.kind=CB_GET_CARD; survivor_q.id=cards[2]; assert(cb_store_query(store,&survivor_q,&unchanged)==CB_OK);
    assert(unchanged.length==survivor_card.length && !memcmp(unchanged.json,survivor_card.json,unchanged.length)); cb_query_result_free(&unchanged); cb_query_result_free(&survivor_card);
    survivor_q.id=cards[0]; assert(cb_store_query(store,&survivor_q,&unchanged)==CB_NOT_FOUND); survivor_q.id=cards[1]; assert(cb_store_query(store,&survivor_q,&unchanged)==CB_NOT_FOUND);
    survivor_q.kind=CB_GET_BOARD; survivor_q.id=boards[0]; assert(cb_store_query(store,&survivor_q,&unchanged)==CB_NOT_FOUND);
    (void)snprintf(trace_board_dir,sizeof(trace_board_dir),"boards/%s",boards[0]);
    (void)snprintf(trace_cards_dir,sizeof(trace_cards_dir),"boards/%s/cards",boards[0]);
    (void)snprintf(trace_board,sizeof(trace_board),"boards/%s/board.json",boards[0]);
    (void)snprintf(trace_card,sizeof(trace_card),"boards/%s/cards/%s.json",boards[0],cards[0]);
    trace_seen=0; trace_unlink_next=fs->unlink; trace_rmdir_next=fs->rmdir; trace_sync_next=fs->sync_dir; trace_replace_next=fs->replace;
    fs->unlink=trace_unlink; fs->rmdir=trace_rmdir; fs->sync_dir=trace_sync; fs->replace=trace_replace;
    cb_sim_fs_fail_after(sim,failure); if (failure) cb_sim_fs_interrupt_at_fault(sim);
    cb_status status=cb_store_checkpoint(store); size_t calls=cb_sim_fs_calls(sim);
    fs->unlink=trace_unlink_next; fs->rmdir=trace_rmdir_next; fs->sync_dir=trace_sync_next; fs->replace=trace_replace_next;
    if (failure) assert(!cb_sim_fs_fault_pending(sim)); else assert(status==CB_OK);
    if (!failure) assert(trace_seen==(CARD_UNLINK|CARD_SYNC|BOARD_UNLINK|CARDS_RMDIR|BOARD_SYNC|BOARD_RMDIR|BOARDS_SYNC|MANIFEST_REPLACE|ROOT_SYNC|JOURNAL_UNLINK|JOURNAL_SYNC));
    crash_store(sim,store); store=NULL;
    /* A captured crash image also contains the instrumented function table. */
    fs->unlink=trace_unlink_next; fs->rmdir=trace_rmdir_next; fs->sync_dir=trace_sync_next; fs->replace=trace_replace_next;
    char bytes[4096],old_path[160]; cb_fs_handle h; size_t n; cb_manifest manifest={0};
    assert(fs->open(fs->ctx,"database.json",CB_FS_READ,&h)==CB_FS_OK);
    assert(fs->read(fs->ctx,h,bytes,sizeof(bytes),&n)==CB_FS_OK && cb_manifest_decode(bytes,n,&manifest)==CB_MANIFEST_OK);
    assert(fs->close(fs->ctx,h)==CB_FS_OK && (manifest.checkpoint_sequence==5 || manifest.checkpoint_sequence==7));
    cb_fs_status old=fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ,&h);
    assert(old==CB_FS_OK || old==CB_FS_NOT_FOUND); if (old==CB_FS_OK) assert(fs->close(fs->ctx,h)==CB_FS_OK);
    if (manifest.checkpoint_sequence==5) assert(old==CB_FS_OK);
    if (!failure) assert(manifest.checkpoint_sequence==7 && old==CB_FS_NOT_FOUND);
    assert(fs->open(fs->ctx,"journal/000000000002.log",CB_FS_READ,&h)==CB_FS_OK && fs->close(fs->ctx,h)==CB_FS_OK);
    assert(cb_store_open(fs,&opts,&store)==CB_OK); char *actual=capture(store); assert(!strcmp(actual,expected)); free(actual);
    assert(cb_store_checkpoint(store)==CB_OK); crash_store(sim,store); store=NULL;
    assert(fs->open(fs->ctx,"database.json",CB_FS_READ,&h)==CB_FS_OK);
    assert(fs->read(fs->ctx,h,bytes,sizeof(bytes),&n)==CB_FS_OK && cb_manifest_decode(bytes,n,&manifest)==CB_MANIFEST_OK && manifest.checkpoint_sequence==7);
    assert(fs->close(fs->ctx,h)==CB_FS_OK);
    assert(fs->open(fs->ctx,"journal/000000000002.log",CB_FS_READ,&h)==CB_FS_OK && fs->close(fs->ctx,h)==CB_FS_OK);
    assert(fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ,&h)==CB_FS_NOT_FOUND);
    (void)snprintf(old_path,sizeof(old_path),"boards/%s/board.json",boards[0]);
    assert(fs->open(fs->ctx,old_path,CB_FS_READ,&h)==CB_FS_NOT_FOUND);
    for (size_t i=0;i<2;++i) {
        (void)snprintf(old_path,sizeof(old_path),"boards/%s/cards/%s.json",boards[0],cards[i]);
        assert(fs->open(fs->ctx,old_path,CB_FS_READ,&h)==CB_FS_NOT_FOUND);
    }
    entry_check absent={boards[0],0}; assert(fs->list(fs->ctx,"boards",find_entry,&absent)==CB_FS_OK && !absent.found);
    (void)snprintf(old_path,sizeof(old_path),"boards/%s/board.json",boards[1]); assert(fs->open(fs->ctx,old_path,CB_FS_READ,&h)==CB_FS_OK && fs->close(fs->ctx,h)==CB_FS_OK);
    (void)snprintf(old_path,sizeof(old_path),"boards/%s/cards/%s.json",boards[1],cards[2]); assert(fs->open(fs->ctx,old_path,CB_FS_READ,&h)==CB_FS_OK && fs->close(fs->ctx,h)==CB_FS_OK);
    assert(cb_store_open(fs,&opts,&store)==CB_OK); actual=capture(store); assert(!strcmp(actual,expected)); free(actual); free(expected);
    store->core->writer.size=16u*1024u*1024u;
    memset(&cmd,0,sizeof(cmd)); cmd.kind=CB_BOARD_CREATE; cmd.as.board_create.prefix=SLICE("CC");
    cmd.as.board_create.name=SLICE("Continuation"); cmd.as.board_create.description=SLICE("");
    assert(cb_store_execute(store,&cmd,&result)==CB_OK && result.sequence==8 && store->core->writer.segment==3);
    cb_commit_result_free(&result); char *continued=capture(store); crash_store(sim,store); store=NULL;
    assert(cb_store_open(fs,&opts,&store)==CB_OK); actual=capture(store); assert(!strcmp(actual,continued));
    free(actual); free(continued); assert(cb_store_close(store)==CB_OK); cb_sim_fs_destroy(sim); return calls;
}
static size_t test_run(size_t failure,int during_checkpoint,const char *expected,char **baseline)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    test_context ctx={0,0}; cb_store_options opts={random_id,&ctx,clock_now,NULL,monotonic,&ctx}; cb_store *store=NULL;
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
    if (during_checkpoint==1) {
        /* Force rotation without requiring a 16 MiB simulated file, so the
         * checkpoint enumeration also reaches old-segment reclamation. */
        store->core->writer.size=16u*1024u*1024u;
        assert(cb_store_execute(store,&command,&result)==CB_OK && store->core->writer.segment==2);
        cb_commit_result_free(&result);
    }
    if (during_checkpoint==2) { store->core->writer.size=16u*1024u*1024u; cb_sim_fs_short_writes(sim,16); }
    char *before=capture(store);
    rotation_synced=0; if (during_checkpoint==2) { rotation_sync_next=fs->sync_dir; fs->sync_dir=rotation_sync; }
    cb_sim_fs_fail_after(sim,failure);
    if (failure) cb_sim_fs_interrupt_at_fault(sim);
    cb_status status=during_checkpoint==1?cb_store_checkpoint(store):cb_store_execute(store,&command,&result);
    size_t calls=cb_sim_fs_calls(sim);
    if (failure) assert(!cb_sim_fs_fault_pending(sim));
    if (!failure) { assert(status==CB_OK); *baseline=capture(store); }
    if (during_checkpoint!=1 && status==CB_OK) { assert(result.sequence==2 && !result.no_op); cb_commit_result_free(&result); }
    if (during_checkpoint==2) {
        assert(cb_sim_fs_capacity_faults(sim)==0);
        if (failure) {
            assert(status==CB_OUTCOME_UNKNOWN && store->core->writer.poisoned);
            char *unchanged=capture(store); assert(!strcmp(unchanged,before)); free(unchanged);
            command.as.card_create.title=SLICE("Rejected while poisoned"); size_t calls_before=cb_sim_fs_calls(sim);
            assert(cb_store_execute(store,&command,&result)==CB_OUTCOME_UNKNOWN && cb_sim_fs_calls(sim)==calls_before);
            unchanged=capture(store); assert(!strcmp(unchanged,before)); free(unchanged); assert(cb_sim_fs_capacity_faults(sim)==0);
        } else assert(status==CB_OK && !store->core->writer.poisoned && rotation_synced);
        fs->sync_dir=rotation_sync_next;
    }
    crash_store(sim,store); store=NULL;
    if (during_checkpoint==2) fs->sync_dir=rotation_sync_next;
    if (during_checkpoint==2) {
        cb_fs_handle h; cb_fs_status present=fs->open(fs->ctx,"journal/000000000002.log",CB_FS_READ,&h);
        assert(present==(rotation_synced?CB_FS_OK:CB_FS_NOT_FOUND));
        if (present==CB_FS_OK) {
            unsigned char header[CB_JOURNAL_HEADER_SIZE]; size_t n; uint64_t segment,first;
            assert(fs->read(fs->ctx,h,header,sizeof(header),&n)==CB_FS_OK && n==sizeof(header));
            assert(cb_journal_header_decode(header,n,&segment,&first)==CB_JOURNAL_OK && segment==2 && first==2);
            assert(fs->close(fs->ctx,h)==CB_FS_OK);
        }
        if (!failure) assert(present==CB_FS_OK);
    }
    if (!failure) cb_sim_fs_short_reads(sim,17);
    assert(cb_store_open(fs,&opts,&store)==CB_OK);
    if (during_checkpoint==1) assert(store->core->writer.segment==2);
    char *after=capture(store); const char *committed=expected?expected:*baseline;
    assert(committed && (!strcmp(after,before) || !strcmp(after,committed)));
    if (during_checkpoint==1 || status==CB_OK) assert(!strcmp(after,committed));
    unsigned long long recovered_sequence=strtoull(after,NULL,10);
    free(before); free(after);
    cb_query q={0}; cb_query_result qr; q.kind=CB_LIST_CARDS;
    assert(cb_store_query(store,&q,&qr)==CB_OK); doc=yyjson_read(qr.json,qr.length,0); assert(doc);
    size_t count=yyjson_arr_size(yyjson_doc_get_root(doc));
    assert(count<=1 && ((during_checkpoint==1 || status==CB_OK)?count==1:1));
    if (count) {
        yyjson_val *card_image=yyjson_arr_get(yyjson_doc_get_root(doc),0);
        assert(yyjson_equals_str(yyjson_obj_get(card_image,"board_id"),board));
        assert(yyjson_equals_str(yyjson_obj_get(card_image,"column_id"),column));
        assert(yyjson_equals_str(yyjson_obj_get(card_image,"title"),"Card"));
        assert(yyjson_get_uint(yyjson_obj_get(card_image,"number"))==1 && yyjson_get_uint(yyjson_obj_get(card_image,"revision"))==1);
        assert(yyjson_get_uint(yyjson_obj_get(card_image,"position"))==1024);
        assert(yyjson_get_str(yyjson_obj_get(card_image,"created_at")) && yyjson_get_str(yyjson_obj_get(card_image,"updated_at")));
    }
    yyjson_doc_free(doc); cb_query_result_free(&qr);
    memset(&q,0,sizeof(q)); q.kind=CB_GET_BOARD; q.id=board; assert(cb_store_query(store,&q,&qr)==CB_OK);
    doc=yyjson_read(qr.json,qr.length,0); assert(doc);
    assert(yyjson_get_uint(yyjson_obj_get(yyjson_doc_get_root(doc),"next_card_number"))==count+1);
    assert(yyjson_get_uint(yyjson_obj_get(yyjson_doc_get_root(doc),"revision"))==count+1);
    yyjson_doc_free(doc); cb_query_result_free(&qr);
    /* A recovered store must be writable and its next card number must not
     * collide with a mutation recovered from an ambiguous outcome. */
    memset(&command,0,sizeof(command)); command.kind=CB_CARD_CREATE; command.board_id=board;
    command.as.card_create.column_id=column; command.as.card_create.title=SLICE("After restart");
    command.as.card_create.description=SLICE("");
    assert(cb_store_execute(store,&command,&result)==CB_OK && !result.no_op && result.sequence==recovered_sequence+1);
    doc=yyjson_read(result.primary_json,result.primary_length,0); assert(doc);
    assert(yyjson_get_uint(yyjson_obj_get(yyjson_doc_get_root(doc),"number"))==count+1);
    yyjson_doc_free(doc); cb_commit_result_free(&result);
    char *continued=capture(store);
    crash_store(sim,store); store=NULL;
    assert(cb_store_open(fs,&opts,&store)==CB_OK);
    after=capture(store); assert(!strcmp(after,continued)); free(after); free(continued);
    memset(&q,0,sizeof(q)); q.kind=CB_LIST_CARDS;
    assert(cb_store_query(store,&q,&qr)==CB_OK); doc=yyjson_read(qr.json,qr.length,0); assert(doc);
    assert(yyjson_arr_size(yyjson_doc_get_root(doc))==count+1);
    yyjson_doc_free(doc); cb_query_result_free(&qr);
    assert(cb_store_close(store)==CB_OK); cb_sim_fs_destroy(sim); return calls;
}
int main(void)
{
    repeated_materialization();
    reused_card_id(0); reused_card_id(1);
    size_t deletion_calls=deletion_checkpoint(0);
    for (size_t i=1;i<=deletion_calls;++i) (void)deletion_checkpoint(i);
    char *command_expected=NULL,*checkpoint_expected=NULL,*rotation_expected=NULL;
    size_t command_calls=test_run(0,0,NULL,&command_expected), checkpoint_calls=test_run(0,1,NULL,&checkpoint_expected);
    size_t rotation_calls=test_run(0,2,NULL,&rotation_expected);
    for (size_t i=1;i<=command_calls;++i) (void)test_run(i,0,command_expected,NULL);
    for (size_t i=1;i<=checkpoint_calls;++i) (void)test_run(i,1,checkpoint_expected,NULL);
    for (size_t i=1;i<=rotation_calls;++i) (void)test_run(i,2,rotation_expected,NULL);
    free(command_expected); free(checkpoint_expected); free(rotation_expected);
    return 0;
}

