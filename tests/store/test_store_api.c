#include "canban/store.h"
#include "sim_fs.h"
#include <yyjson.h>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>
static cb_fs_status random_id(void *ctx,unsigned char *out,size_t n)
{ unsigned *x=ctx; ++*x; memset(out,(int)(*x & 255),n); return CB_FS_OK; }
static cb_fs_status clock_now(void *ctx,char out[21])
{ (void)ctx; memcpy(out,"2026-12-27T00:00:00Z",21); return CB_FS_OK; }
static cb_fs_status monotonic(void *ctx,uint64_t *out)
{ (void)ctx; *out=1; return CB_FS_OK; }
#define SLICE(s) (cb_slice){s,sizeof(s)-1}
static void optional_fields(void)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    unsigned seed=0; cb_store_options opts={random_id,&seed,clock_now,NULL,monotonic,NULL}; cb_store *store=NULL;
    assert(cb_store_create(fs,&opts,&store)==CB_OK);
    cb_command cmd={0}; cb_commit_result result; cmd.kind=CB_BOARD_CREATE;
    cmd.as.board_create.prefix=SLICE("AA"); cmd.as.board_create.name=SLICE("Board"); cmd.as.board_create.description=SLICE("");
    assert(cb_store_execute(store,&cmd,&result)==CB_OK); char board[33],column[33]; memcpy(board,result.primary_id,33);
    yyjson_doc *doc=yyjson_read(result.primary_json,result.primary_length,0); assert(doc);
    yyjson_val *cols=yyjson_obj_get(yyjson_doc_get_root(doc),"columns");
    memcpy(column,yyjson_get_str(yyjson_obj_get(yyjson_arr_get(cols,0),"id")),33);
    yyjson_doc_free(doc); cb_commit_result_free(&result);
    cb_slice alice=SLICE("Alice"); memset(&cmd,0,sizeof(cmd)); cmd.kind=CB_CARD_CREATE; cmd.board_id=board;
    cmd.as.card_create.column_id=column; cmd.as.card_create.title=SLICE("Card");
    cmd.as.card_create.description=SLICE(""); cmd.as.card_create.assignee=&alice;
    assert(cb_store_execute(store,&cmd,&result)==CB_OK); char card[33]; memcpy(card,result.primary_id,33); cb_commit_result_free(&result);
    memset(&cmd,0,sizeof(cmd)); cmd.kind=CB_CARD_UPDATE; cmd.entity_id=card; cmd.expected=(cb_expected_revision){1,1};
    cb_sim_fs_fail_after(sim,0);
    assert(cb_store_execute(store,&cmd,&result)==CB_OK && result.no_op && result.sequence==2 && cb_sim_fs_calls(sim)==0);
    cb_commit_result_free(&result);
    cmd.as.card_update.assignee.present=1; cmd.as.card_update.assignee.value=NULL;
    assert(cb_store_execute(store,&cmd,&result)==CB_OK && !result.no_op && result.sequence==3); cb_commit_result_free(&result);
    cmd.expected.value=2; cb_sim_fs_fail_after(sim,0);
    assert(cb_store_execute(store,&cmd,&result)==CB_OK && result.no_op && result.sequence==3 && cb_sim_fs_calls(sim)==0);
    cb_commit_result_free(&result);
    cb_slice invalid=SLICE("not-a-date"); cmd.as.card_update.due_date=(cb_optional_text_update){1,&invalid};
    assert(cb_store_execute(store,&cmd,&result)==CB_INVALID_ARGUMENT && cb_sim_fs_calls(sim)==0);
    assert(cb_store_close(store)==CB_OK); store=NULL; assert(cb_store_open(fs,&opts,&store)==CB_OK);
    cb_query q={0}; cb_query_result qr; q.kind=CB_GET_CARD; q.id=card;
    assert(cb_store_query(store,&q,&qr)==CB_OK && qr.sequence==3);
    doc=yyjson_read(qr.json,qr.length,0); assert(doc);
    assert(yyjson_is_null(yyjson_obj_get(yyjson_doc_get_root(doc),"assignee")));
    yyjson_doc_free(doc); cb_query_result_free(&qr);
    assert(cb_store_close(store)==CB_OK); cb_sim_fs_destroy(sim);
}
static void malformed_snapshot_and_entry(void)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    unsigned seed=0; cb_store_options opts={random_id,&seed,clock_now,NULL,monotonic,NULL}; cb_store *store=NULL;
    assert(cb_store_create(fs,&opts,&store)==CB_OK);
    cb_command cmd={0}; cb_commit_result result; cmd.kind=CB_BOARD_CREATE;
    cmd.as.board_create.prefix=SLICE("AA"); cmd.as.board_create.name=SLICE("Board");
    cmd.as.board_create.description=SLICE("");
    assert(cb_store_execute(store,&cmd,&result)==CB_OK); char board[33]; memcpy(board,result.primary_id,33);
    cb_commit_result_free(&result); assert(cb_store_close(store)==CB_OK); store=NULL;
    cb_fs_handle h; size_t n; char path[128],saved[4096];
    assert(snprintf(path,sizeof(path),"boards/%s/board.json",board)>0);
    assert(fs->open(fs->ctx,path,CB_FS_READ_WRITE,&h)==CB_FS_OK);
    assert(fs->read(fs->ctx,h,saved,sizeof(saved),&n)==CB_FS_OK && n>0); size_t saved_size=n;
    assert(fs->truncate(fs->ctx,h,0)==CB_FS_OK && fs->seek(fs->ctx,h,0)==CB_FS_OK);
    assert(fs->write(fs->ctx,h,"{}",2,&n)==CB_FS_OK && n==2);
    assert(fs->flush(fs->ctx,h)==CB_FS_OK && fs->close(fs->ctx,h)==CB_FS_OK);
    assert(cb_store_open(fs,&opts,&store)==CB_CORRUPT && !store);
    assert(fs->open(fs->ctx,path,CB_FS_READ_WRITE,&h)==CB_FS_OK);
    assert(fs->truncate(fs->ctx,h,0)==CB_FS_OK && fs->seek(fs->ctx,h,0)==CB_FS_OK);
    assert(fs->write(fs->ctx,h,saved,saved_size,&n)==CB_FS_OK && n==saved_size);
    assert(fs->flush(fs->ctx,h)==CB_FS_OK && fs->close(fs->ctx,h)==CB_FS_OK);
    assert(fs->open(fs->ctx,"journal/unexpected",CB_FS_CREATE_EXCLUSIVE,&h)==CB_FS_OK);
    assert(fs->flush(fs->ctx,h)==CB_FS_OK && fs->close(fs->ctx,h)==CB_FS_OK);
    assert(fs->sync_dir(fs->ctx,"journal")==CB_FS_OK);
    assert(cb_store_open(fs,&opts,&store)==CB_CORRUPT && !store);
    assert(fs->open(fs->ctx,"journal/unexpected",CB_FS_READ,&h)==CB_FS_OK);
    assert(fs->close(fs->ctx,h)==CB_FS_OK && fs->unlink(fs->ctx,"journal/unexpected")==CB_FS_OK);
    assert(fs->sync_dir(fs->ctx,"journal")==CB_FS_OK);
    assert(cb_store_open(fs,&opts,&store)==CB_OK && cb_store_close(store)==CB_OK);
    cb_sim_fs_destroy(sim);
}
static void label_updates(void)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    unsigned seed=0; cb_store_options opts={random_id,&seed,clock_now,NULL,monotonic,NULL}; cb_store *store=NULL;
    assert(cb_store_create(fs,&opts,&store)==CB_OK);
    cb_command cmd={0}; cb_commit_result result;
    cmd.kind=CB_BOARD_CREATE; cmd.as.board_create.prefix=SLICE("AA");
    cmd.as.board_create.name=SLICE("Board"); cmd.as.board_create.description=SLICE("");
    assert(cb_store_execute(store,&cmd,&result)==CB_OK); char board[33]; memcpy(board,result.primary_id,33);
    cb_commit_result_free(&result);
    memset(&cmd,0,sizeof(cmd)); cmd.kind=CB_LABEL_ADD; cmd.board_id=board;
    cmd.expected=(cb_expected_revision){1,1}; cmd.as.label.name=SLICE("First");
    assert(cb_store_execute(store,&cmd,&result)==CB_OK && result.sequence==2);
    char label[33]; memcpy(label,result.primary_id,33); cb_commit_result_free(&result);
    cmd.kind=CB_LABEL_UPDATE; cmd.entity_id=label; cmd.expected.value=2; cmd.as.label.name=SLICE("Updated");
    assert(cb_store_execute(store,&cmd,&result)==CB_OK && result.sequence==3); cb_commit_result_free(&result);
    cmd.expected.value=3; cb_sim_fs_fail_after(sim,0);
    assert(cb_store_execute(store,&cmd,&result)==CB_OK && result.no_op && result.sequence==3);
    assert(cb_sim_fs_calls(sim)==0); cb_commit_result_free(&result);
    cmd.expected.value=2;
    assert(cb_store_execute(store,&cmd,&result)==CB_CONFLICT && result.actual_revision==3);
    assert(cb_sim_fs_calls(sim)==0);
    cmd.expected.value=3; cmd.as.label.name=SLICE("");
    assert(cb_store_execute(store,&cmd,&result)==CB_INVALID_ARGUMENT && cb_sim_fs_calls(sim)==0);
    assert(cb_store_close(store)==CB_OK); store=NULL;
    assert(cb_store_open(fs,&opts,&store)==CB_OK);
    cb_query q={0}; cb_query_result qr; q.kind=CB_GET_BOARD; q.id=board;
    assert(cb_store_query(store,&q,&qr)==CB_OK && qr.sequence==3);
    yyjson_doc *doc=yyjson_read(qr.json,qr.length,0); assert(doc);
    yyjson_val *labels=yyjson_obj_get(yyjson_doc_get_root(doc),"labels");
    assert(yyjson_arr_size(labels)==1);
    assert(yyjson_equals_str(yyjson_obj_get(yyjson_arr_get(labels,0),"name"),"Updated"));
    yyjson_doc_free(doc); cb_query_result_free(&qr);
    assert(cb_store_close(store)==CB_OK); cb_sim_fs_destroy(sim);
}
int main(void)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    unsigned seed=0; cb_store_options opts={random_id,&seed,clock_now,NULL,monotonic,NULL}; cb_store *store=NULL;
    assert(cb_store_create(fs,&opts,&store)==CB_OK);
    cb_command command={0}; cb_commit_result result;
    command.kind=CB_BOARD_CREATE; command.as.board_create.prefix=SLICE("CB"); command.as.board_create.name=SLICE("Board"); command.as.board_create.description=SLICE("");
    cb_slice config=SLICE("{\"theme\":\"dark\"}"); command.as.board_create.config_json=&config;
    assert(cb_store_execute(store,&command,&result)==CB_OK && result.sequence==1 && result.primary_json && result.changes_json);
    char board[33]; memcpy(board,result.primary_id,33);
    yyjson_doc *doc=yyjson_read(result.primary_json,result.primary_length,0); assert(doc);
    assert(yyjson_equals_str(yyjson_obj_get(yyjson_obj_get(yyjson_doc_get_root(doc),"config"),"theme"),"dark"));
    yyjson_val *cols=yyjson_obj_get(yyjson_doc_get_root(doc),"columns"); char column[33];
    memcpy(column,yyjson_get_str(yyjson_obj_get(yyjson_arr_get(cols,0),"id")),33);
    yyjson_doc_free(doc); cb_commit_result_free(&result);
    memset(&command,0,sizeof(command)); command.kind=CB_BOARD_UPDATE; command.board_id=board;
    command.expected=(cb_expected_revision){1,1}; command.as.board_update.config_json=(cb_optional_text_update){1,&config};
    assert(cb_store_execute(store,&command,&result)==CB_OK && result.no_op && result.sequence==1); cb_commit_result_free(&result);
    cb_slice invalid=SLICE("{\"x\":1,\"x\":2}"); command.as.board_update.config_json.value=&invalid;
    cb_sim_fs_fail_after(sim,0);
    assert(cb_store_execute(store,&command,&result)==CB_INVALID_ARGUMENT && cb_sim_fs_calls(sim)==0);
    command.expected.value=99;
    assert(cb_store_execute(store,&command,&result)==CB_CONFLICT && result.actual_revision==1 && cb_sim_fs_calls(sim)==0);
    memset(&command,0,sizeof(command)); command.kind=CB_CARD_CREATE; command.board_id=board;
    command.as.card_create.column_id=column; command.as.card_create.title=SLICE("Alpha task"); command.as.card_create.description=SLICE("description");
    assert(cb_store_execute(store,&command,&result)==CB_OK && result.sequence==2);
    char card[33]; memcpy(card,result.primary_id,33); cb_commit_result_free(&result);
    cb_query q={0}; cb_query_result qr; q.kind=CB_LIST_CARDS; q.board_id=board; cb_slice search=SLICE("Alpha"); q.search=&search;
    assert(cb_store_query(store,&q,&qr)==CB_OK && qr.sequence==2);
    doc=yyjson_read(qr.json,qr.length,0); assert(doc && yyjson_arr_size(yyjson_doc_get_root(doc))==1); yyjson_doc_free(doc); cb_query_result_free(&qr);
    assert(cb_store_checkpoint(store)==CB_OK);
    assert(cb_store_close(store)==CB_OK); store=NULL;
    assert(cb_store_open(fs,&opts,&store)==CB_OK);
    memset(&q,0,sizeof(q)); q.kind=CB_GET_CARD; q.id=card;
    assert(cb_store_query(store,&q,&qr)==CB_OK && qr.sequence==2); cb_query_result_free(&qr);
    memset(&command,0,sizeof(command)); command.kind=CB_CARD_DELETE; command.entity_id=card; command.expected=(cb_expected_revision){1,1};
    assert(cb_store_execute(store,&command,&result)==CB_OK); cb_commit_result_free(&result);
    memset(&command,0,sizeof(command)); command.kind=CB_BOARD_DELETE; command.board_id=board; command.expected=(cb_expected_revision){1,2};
    assert(cb_store_execute(store,&command,&result)==CB_OK); cb_commit_result_free(&result);
    assert(cb_store_close(store)==CB_OK); store=NULL;
    assert(cb_store_open(fs,&opts,&store)==CB_OK);
    memset(&q,0,sizeof(q)); q.kind=CB_LIST_BOARDS; assert(cb_store_query(store,&q,&qr)==CB_OK);
    doc=yyjson_read(qr.json,qr.length,0); assert(doc && yyjson_arr_size(yyjson_doc_get_root(doc))==0);
    yyjson_doc_free(doc); cb_query_result_free(&qr); assert(cb_store_close(store)==CB_OK);
    cb_sim_fs_destroy(sim); label_updates(); malformed_snapshot_and_entry(); optional_fields(); return 0;
}

