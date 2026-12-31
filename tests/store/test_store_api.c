#include "canban/store.h"
#include "sim_fs.h"
#include "store_internal.h"
#include "change_codec.h"
#include "canban/journal.h"
#include <yyjson.h>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static cb_fs_status random_id(void *ctx,unsigned char *out,size_t n)
{ unsigned *x=ctx; ++*x; memset(out,(int)(*x & 255),n); return CB_FS_OK; }
static cb_fs_status clock_now(void *ctx,char out[21])
{ (void)ctx; memcpy(out,"2026-12-27T00:00:00Z",21); return CB_FS_OK; }
static cb_fs_status monotonic(void *ctx,uint64_t *out)
{ (void)ctx; *out=1; return CB_FS_OK; }
#define SLICE(s) (cb_slice){s,sizeof(s)-1}
static size_t read_file(cb_fs *fs,const char *path,unsigned char *data,size_t cap)
{
    cb_fs_handle h; size_t n; assert(fs->open(fs->ctx,path,CB_FS_READ,&h)==CB_FS_OK);
    assert(fs->read(fs->ctx,h,data,cap,&n)==CB_FS_OK && n<cap);
    assert(fs->close(fs->ctx,h)==CB_FS_OK); return n;
}
static void replace_file(cb_fs *fs,const char *path,const unsigned char *data,size_t size)
{
    cb_fs_handle h; size_t n; assert(fs->open(fs->ctx,path,CB_FS_READ_WRITE,&h)==CB_FS_OK);
    assert(fs->truncate(fs->ctx,h,0)==CB_FS_OK && fs->seek(fs->ctx,h,0)==CB_FS_OK);
    assert(fs->write(fs->ctx,h,data,size,&n)==CB_FS_OK && n==size);
    assert(fs->flush(fs->ctx,h)==CB_FS_OK && fs->close(fs->ctx,h)==CB_FS_OK);
}
static void corrupt_replay_and_version(void)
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
    memset(&cmd,0,sizeof(cmd)); cmd.kind=CB_CARD_CREATE; cmd.board_id=board;
    cmd.as.card_create.column_id=column; cmd.as.card_create.title=SLICE("Card"); cmd.as.card_create.description=SLICE("");
    assert(cb_store_execute(store,&cmd,&result)==CB_OK && result.sequence==2); cb_commit_result_free(&result);
    cb_sim_fs_crash(sim); cb_store_abort(store->core); free(store); store=NULL;
    const char *path="journal/000000000001.log"; unsigned char original[8192],modified[8192],observed[8192];
    size_t size=read_file(fs,path,original,sizeof(original)); memcpy(modified,original,size);
    cb_journal_record first,second,verify;
    assert(cb_journal_record_decode(original+CB_JOURNAL_HEADER_SIZE,size-CB_JOURNAL_HEADER_SIZE,&first)==CB_JOURNAL_OK && first.sequence==1);
    size_t offset=CB_JOURNAL_HEADER_SIZE+first.frame_size;
    assert(cb_journal_record_decode(original+offset,size-offset,&second)==CB_JOURNAL_OK && second.sequence==2);
    char *payload=malloc(second.payload_size+1); assert(payload); memcpy(payload,second.payload,second.payload_size); payload[second.payload_size]=0;
    char *field=strstr(payload,"\"column_id\":\""); assert(field); field+=strlen("\"column_id\":\"");
    assert(!memcmp(field,column,32)); memset(field,'f',32); assert(memcmp(field,column,32));
    assert(cb_changes_visit(payload,second.payload_size,cb_change_validate_image,NULL)==CB_CHANGE_OK);
    size_t written; assert(cb_journal_record_encode(modified+offset,size-offset,2,payload,second.payload_size,&written)==CB_JOURNAL_OK && written==second.frame_size);
    free(payload); assert(cb_journal_record_decode(modified+offset,written,&verify)==CB_JOURNAL_OK && verify.sequence==2);
    replace_file(fs,path,modified,size); cb_sim_fs_crash(sim);
    assert(cb_store_open(fs,&opts,&store)==CB_CORRUPT && !store);
    assert(read_file(fs,path,observed,sizeof(observed))==size && !memcmp(observed,modified,size));
    replace_file(fs,path,original,size); assert(cb_store_open(fs,&opts,&store)==CB_OK);
    cb_query q={0}; cb_query_result qr; q.kind=CB_LIST_CARDS;
    assert(cb_store_query(store,&q,&qr)==CB_OK && qr.sequence==2); cb_query_result_free(&qr);
    assert(cb_store_close(store)==CB_OK); store=NULL;
    path="database.json"; size=read_file(fs,path,original,sizeof(original)); memcpy(modified,original,size);
    modified[size]=0; char *version=strstr((char *)modified,"\"format_version\": 1"); assert(version);
    version+=strlen("\"format_version\": "); *version='9'; replace_file(fs,path,modified,size); cb_sim_fs_crash(sim);
    assert(cb_store_open(fs,&opts,&store)==CB_UNSUPPORTED_VERSION && !store);
    assert(read_file(fs,path,observed,sizeof(observed))==size && !memcmp(observed,modified,size));
    replace_file(fs,path,original,size); assert(cb_store_open(fs,&opts,&store)==CB_OK);
    assert(cb_store_close(store)==CB_OK); cb_sim_fs_destroy(sim);
}
static char *whole_state(cb_store *s);
static void rejected_unchanged(cb_store *s,cb_sim_fs *sim,cb_command *cmd,cb_status expected);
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
    cb_query board_query={0}; cb_query_result original_board,actual_board; board_query.kind=CB_GET_BOARD; board_query.id=board;
    assert(cb_store_query(store,&board_query,&original_board)==CB_OK && original_board.sequence==2);
    memset(&cmd,0,sizeof(cmd)); cmd.kind=CB_CARD_UPDATE; cmd.entity_id=card; cmd.expected=(cb_expected_revision){1,1};
    char *before=whole_state(store); cb_sim_fs_fail_after(sim,0);
    assert(cb_store_execute(store,&cmd,&result)==CB_OK && result.no_op && result.sequence==2 && result.actual_revision==1 && cb_sim_fs_calls(sim)==0);
    cb_commit_result_free(&result); char *after=whole_state(store); assert(!strcmp(before,after)); free(before); free(after);
    cmd.as.card_update.assignee.present=1; cmd.as.card_update.assignee.value=NULL;
    assert(cb_store_execute(store,&cmd,&result)==CB_OK && !result.no_op && result.sequence==3); cb_commit_result_free(&result);
    cmd.expected.value=2; before=whole_state(store); cb_sim_fs_fail_after(sim,0);
    assert(cb_store_execute(store,&cmd,&result)==CB_OK && result.no_op && result.sequence==3 && result.actual_revision==2 && cb_sim_fs_calls(sim)==0);
    cb_commit_result_free(&result); after=whole_state(store); assert(!strcmp(before,after)); free(before); free(after);
    cb_slice invalid=SLICE("not-a-date"); cmd.as.card_update.due_date=(cb_optional_text_update){1,&invalid};
    rejected_unchanged(store,sim,&cmd,CB_INVALID_ARGUMENT);
    cb_slice high=SLICE("high"), date=SLICE("2028-02-29"),bad_priority=SLICE("critical");
    cmd.as.card_update.priority=(cb_optional_text_update){1,&bad_priority}; cmd.as.card_update.due_date.value=&date;
    rejected_unchanged(store,sim,&cmd,CB_INVALID_ARGUMENT);
    cmd.as.card_update.priority.value=&high;
    assert(cb_store_execute(store,&cmd,&result)==CB_OK && !result.no_op && result.sequence==4);
    doc=yyjson_read(result.primary_json,result.primary_length,0); assert(doc); yyjson_val *image=yyjson_doc_get_root(doc);
    assert(yyjson_get_uint(yyjson_obj_get(image,"revision"))==3);
    assert(yyjson_equals_str(yyjson_obj_get(image,"priority"),"high") && yyjson_equals_str(yyjson_obj_get(image,"due_date"),"2028-02-29"));
    yyjson_doc_free(doc); cb_commit_result_free(&result);
    char *set_image=whole_state(store);
    cb_sim_fs_crash(sim); cb_store_abort(store->core); free(store); store=NULL;
    assert(cb_store_open(fs,&opts,&store)==CB_OK); after=whole_state(store); assert(!strcmp(set_image,after)); free(set_image); free(after);
    assert(cb_store_query(store,&board_query,&actual_board)==CB_OK && actual_board.sequence==4);
    assert(actual_board.length==original_board.length && !memcmp(actual_board.json,original_board.json,actual_board.length)); cb_query_result_free(&actual_board);
    cb_query q={0}; cb_query_result qr; q.kind=CB_GET_CARD; q.id=card;
    assert(cb_store_query(store,&q,&qr)==CB_OK && qr.sequence==4);
    doc=yyjson_read(qr.json,qr.length,0); assert(doc); image=yyjson_doc_get_root(doc);
    assert(yyjson_get_uint(yyjson_obj_get(image,"revision"))==3 && yyjson_equals_str(yyjson_obj_get(image,"priority"),"high") && yyjson_equals_str(yyjson_obj_get(image,"due_date"),"2028-02-29"));
    yyjson_doc_free(doc); cb_query_result_free(&qr);
    cmd.expected.value=3; before=whole_state(store); cb_sim_fs_fail_after(sim,0);
    assert(cb_store_execute(store,&cmd,&result)==CB_OK && result.no_op && result.sequence==4 && result.actual_revision==3 && cb_sim_fs_calls(sim)==0);
    cb_commit_result_free(&result); after=whole_state(store); assert(!strcmp(before,after)); free(before); free(after);
    cmd.expected.value=2; before=whole_state(store); cb_sim_fs_fail_after(sim,0);
    assert(cb_store_execute(store,&cmd,&result)==CB_CONFLICT && result.actual_revision==3 && cb_sim_fs_calls(sim)==0);
    after=whole_state(store); assert(!strcmp(before,after)); free(before); free(after);
    cmd.expected.value=3; cmd.as.card_update.priority.value=NULL; cmd.as.card_update.due_date.value=NULL;
    assert(cb_store_execute(store,&cmd,&result)==CB_OK && !result.no_op && result.sequence==5);
    doc=yyjson_read(result.primary_json,result.primary_length,0); assert(doc); image=yyjson_doc_get_root(doc);
    assert(yyjson_get_uint(yyjson_obj_get(image,"revision"))==4 && yyjson_is_null(yyjson_obj_get(image,"priority")) && yyjson_is_null(yyjson_obj_get(image,"due_date")));
    yyjson_doc_free(doc); cb_commit_result_free(&result);
    char *clear_image=whole_state(store); cb_sim_fs_crash(sim); cb_store_abort(store->core); free(store); store=NULL;
    assert(cb_store_open(fs,&opts,&store)==CB_OK); after=whole_state(store); assert(!strcmp(clear_image,after)); free(clear_image); free(after);
    assert(cb_store_query(store,&board_query,&actual_board)==CB_OK && actual_board.sequence==5);
    assert(actual_board.length==original_board.length && !memcmp(actual_board.json,original_board.json,actual_board.length)); cb_query_result_free(&actual_board); cb_query_result_free(&original_board);
    q.kind=CB_GET_CARD; q.id=card;
    assert(cb_store_query(store,&q,&qr)==CB_OK && qr.sequence==5);
    doc=yyjson_read(qr.json,qr.length,0); assert(doc);
    assert(yyjson_is_null(yyjson_obj_get(yyjson_doc_get_root(doc),"assignee")));
    assert(yyjson_is_null(yyjson_obj_get(yyjson_doc_get_root(doc),"priority")) && yyjson_is_null(yyjson_obj_get(yyjson_doc_get_root(doc),"due_date")));
    assert(yyjson_get_uint(yyjson_obj_get(yyjson_doc_get_root(doc),"revision"))==4);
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
static char *whole_state(cb_store *s)
{
    cb_query q={0}; cb_query_result b,c; q.kind=CB_LIST_BOARDS; assert(cb_store_query(s,&q,&b)==CB_OK);
    q.kind=CB_LIST_CARDS; assert(cb_store_query(s,&q,&c)==CB_OK && b.sequence==c.sequence);
    char seq[32]; int k=snprintf(seq,sizeof(seq),"%llu\n",(unsigned long long)b.sequence); assert(k>0 && (size_t)k<sizeof(seq));
    size_t n=(size_t)k+b.length+c.length+2; char *out=malloc(n); assert(out);
    memcpy(out,seq,(size_t)k); memcpy(out+k,b.json,b.length); out[k+b.length]='\n';
    memcpy(out+k+b.length+1,c.json,c.length); out[n-1]=0;
    cb_query_result_free(&b); cb_query_result_free(&c); return out;
}
static void rejected_unchanged(cb_store *s,cb_sim_fs *sim,cb_command *cmd,cb_status expected)
{
    char *before=whole_state(s); cb_commit_result result; cb_sim_fs_fail_after(sim,0);
    assert(cb_store_execute(s,cmd,&result)==expected && cb_sim_fs_calls(sim)==0);
    char *after=whole_state(s); assert(!strcmp(before,after)); free(before); free(after);
}
static void command_boundaries(void)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    unsigned seed=0; cb_store_options opts={random_id,&seed,clock_now,NULL,monotonic,NULL}; cb_store *store=NULL;
    assert(cb_store_create(fs,&opts,&store)==CB_OK); cb_command cmd={0}; cb_commit_result result;
    char boards[2][33],cols[2][3][33],labels[2][33],cards[2][33]; uint64_t seq=0;
    for (size_t i=0;i<2;++i) {
        memset(&cmd,0,sizeof(cmd)); cmd.kind=CB_BOARD_CREATE;
        cmd.as.board_create.prefix=i?SLICE("BB"):SLICE("AA"); cmd.as.board_create.name=SLICE("Board"); cmd.as.board_create.description=SLICE("");
        assert(cb_store_execute(store,&cmd,&result)==CB_OK && result.sequence==++seq); memcpy(boards[i],result.primary_id,33);
        yyjson_doc *doc=yyjson_read(result.primary_json,result.primary_length,0); assert(doc);
        yyjson_val *array=yyjson_obj_get(yyjson_doc_get_root(doc),"columns"); assert(yyjson_arr_size(array)==3);
        for (size_t j=0;j<3;++j) memcpy(cols[i][j],yyjson_get_str(yyjson_obj_get(yyjson_arr_get(array,j),"id")),33);
        yyjson_doc_free(doc); cb_commit_result_free(&result);
    }
    memset(&cmd,0,sizeof(cmd)); cmd.kind=CB_COLUMN_ADD; cmd.board_id=boards[0]; cmd.as.column_add.name=SLICE("Backlog");
    rejected_unchanged(store,sim,&cmd,CB_ALREADY_EXISTS);
    for (size_t i=0;i<2;++i) {
        memset(&cmd,0,sizeof(cmd)); cmd.kind=CB_LABEL_ADD; cmd.board_id=boards[i]; cmd.as.label.name=SLICE("Label");
        assert(cb_store_execute(store,&cmd,&result)==CB_OK && result.sequence==++seq); memcpy(labels[i],result.primary_id,33); cb_commit_result_free(&result);
        rejected_unchanged(store,sim,&cmd,CB_ALREADY_EXISTS);
    }
    for (size_t i=0;i<2;++i) {
        memset(&cmd,0,sizeof(cmd)); cmd.kind=CB_CARD_CREATE; cmd.board_id=boards[0];
        cmd.as.card_create.column_id=cols[0][0]; cmd.as.card_create.title=i?SLICE("Two"):SLICE("One"); cmd.as.card_create.description=SLICE("");
        assert(cb_store_execute(store,&cmd,&result)==CB_OK && result.sequence==++seq); memcpy(cards[i],result.primary_id,33); cb_commit_result_free(&result);
    }
    const char *duplicates[]={labels[0],labels[0]},*foreign[]={labels[1]},*own[]={labels[0]};
    memset(&cmd,0,sizeof(cmd)); cmd.kind=CB_CARD_UPDATE; cmd.entity_id=cards[0]; cmd.expected=(cb_expected_revision){1,1};
    cmd.as.card_update.labels_present=1; cmd.as.card_update.labels=duplicates; cmd.as.card_update.label_count=2;
    rejected_unchanged(store,sim,&cmd,CB_INVALID_ARGUMENT);
    cmd.as.card_update.labels=foreign; cmd.as.card_update.label_count=1; rejected_unchanged(store,sim,&cmd,CB_INVALID_ARGUMENT);
    cmd.as.card_update.labels=own;
    assert(cb_store_execute(store,&cmd,&result)==CB_OK && result.sequence==++seq);
    yyjson_doc *d=yyjson_read(result.primary_json,result.primary_length,0); assert(d); yyjson_val *card=yyjson_doc_get_root(d);
    assert(yyjson_get_uint(yyjson_obj_get(card,"revision"))==2 && yyjson_equals_str(yyjson_arr_get(yyjson_obj_get(card,"labels"),0),labels[0]));
    yyjson_doc_free(d); cb_commit_result_free(&result);
    memset(&cmd,0,sizeof(cmd)); cmd.kind=CB_COLUMN_UPDATE; cmd.board_id=boards[0]; cmd.entity_id=cols[0][1];
    cmd.expected=(cb_expected_revision){1,4}; cmd.as.column_update.limit=(cb_limit_update){1,1};
    assert(cb_store_execute(store,&cmd,&result)==CB_OK && result.sequence==++seq); cb_commit_result_free(&result);
    memset(&cmd,0,sizeof(cmd)); cmd.kind=CB_CARD_MOVE; cmd.entity_id=cards[0]; cmd.expected=(cb_expected_revision){1,2}; cmd.as.card_move.destination=cols[0][1];
    assert(cb_store_execute(store,&cmd,&result)==CB_OK && result.sequence==++seq); cb_commit_result_free(&result);
    cmd.entity_id=cards[1]; cmd.expected.value=1; rejected_unchanged(store,sim,&cmd,CB_WIP_LIMIT);
    memset(&cmd,0,sizeof(cmd)); cmd.kind=CB_COLUMN_UPDATE; cmd.board_id=boards[0]; cmd.entity_id=cols[0][1];
    cmd.expected=(cb_expected_revision){1,5}; cmd.as.column_update.limit=(cb_limit_update){1,2};
    assert(cb_store_execute(store,&cmd,&result)==CB_OK && result.sequence==++seq); cb_commit_result_free(&result);
    memset(&cmd,0,sizeof(cmd)); cmd.kind=CB_CARD_MOVE; cmd.entity_id=cards[1]; cmd.expected=(cb_expected_revision){1,1}; cmd.as.card_move.destination=cols[0][1];
    assert(cb_store_execute(store,&cmd,&result)==CB_OK && result.sequence==++seq); cb_commit_result_free(&result);
    cmd.expected.value=2; cmd.as.card_move.anchor.before=cards[0];
    assert(cb_store_execute(store,&cmd,&result)==CB_OK && !result.no_op && result.sequence==++seq);
    d=yyjson_read(result.primary_json,result.primary_length,0); assert(d); card=yyjson_doc_get_root(d);
    assert(yyjson_get_uint(yyjson_obj_get(card,"revision"))==3 && yyjson_get_uint(yyjson_obj_get(card,"position"))==512);
    assert(yyjson_equals_str(yyjson_obj_get(card,"column_id"),cols[0][1])); yyjson_doc_free(d); cb_commit_result_free(&result);
    cmd.expected.value=3; char *before=whole_state(store); cb_sim_fs_fail_after(sim,0);
    assert(cb_store_execute(store,&cmd,&result)==CB_OK && result.no_op && result.sequence==seq && result.actual_revision==3 && cb_sim_fs_calls(sim)==0);
    cb_commit_result_free(&result); char *after=whole_state(store); assert(!strcmp(before,after)); free(before); free(after);
    cmd.expected.value=2; rejected_unchanged(store,sim,&cmd,CB_CONFLICT);
    memset(&cmd,0,sizeof(cmd)); cmd.kind=CB_COLUMN_UPDATE; cmd.board_id=boards[0]; cmd.entity_id=cols[0][1];
    cmd.expected=(cb_expected_revision){1,6}; cmd.as.column_update.limit=(cb_limit_update){1,1}; rejected_unchanged(store,sim,&cmd,CB_WIP_LIMIT);
    for (size_t i=0;i<2;++i) {
        memset(&cmd,0,sizeof(cmd)); cmd.kind=CB_COLUMN_DELETE; cmd.board_id=boards[1]; cmd.entity_id=cols[1][i];
        assert(cb_store_execute(store,&cmd,&result)==CB_OK && result.sequence==++seq); cb_commit_result_free(&result);
    }
    cmd.entity_id=cols[1][2]; rejected_unchanged(store,sim,&cmd,CB_INVALID_ARGUMENT);
    before=whole_state(store); assert(cb_store_close(store)==CB_OK); store=NULL; assert(cb_store_open(fs,&opts,&store)==CB_OK);
    after=whole_state(store); assert(!strcmp(before,after)); free(before); free(after);
    assert(cb_store_close(store)==CB_OK); cb_sim_fs_destroy(sim);
}

/* Exercise both structural operations through commit and journal-only recovery. */
static void structural_roundtrip(void)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    unsigned seed=0; cb_store_options opts={random_id,&seed,clock_now,NULL,monotonic,NULL}; cb_store *store=NULL;
    cb_command cmd={0}; cb_commit_result result; cb_query q={0}; cb_query_result qr;
    assert(cb_store_create(fs,&opts,&store)==CB_OK);
    cmd.kind=CB_BOARD_CREATE; cmd.as.board_create.prefix=SLICE("ST"); cmd.as.board_create.name=SLICE("Board"); cmd.as.board_create.description=SLICE("");
    assert(cb_store_execute(store,&cmd,&result)==CB_OK && result.sequence==1);
    char board[33],first[33],last[33],label[33],card[33]; memcpy(board,result.primary_id,33);
    yyjson_doc *doc=yyjson_read(result.primary_json,result.primary_length,0); assert(doc);
    yyjson_val *columns=yyjson_obj_get(yyjson_doc_get_root(doc),"columns"); assert(yyjson_arr_size(columns)==3);
    memcpy(first,yyjson_get_str(yyjson_obj_get(yyjson_arr_get(columns,0),"id")),33);
    memcpy(last,yyjson_get_str(yyjson_obj_get(yyjson_arr_get(columns,2),"id")),33);
    yyjson_doc_free(doc); cb_commit_result_free(&result);
    memset(&cmd,0,sizeof(cmd)); cmd.kind=CB_COLUMN_MOVE; cmd.board_id=board; cmd.entity_id=last; cmd.as.column_move.anchor.before=first;
    assert(cb_store_execute(store,&cmd,&result)==CB_OK && !result.no_op && result.sequence==2); cb_commit_result_free(&result);
    memset(&cmd,0,sizeof(cmd)); cmd.kind=CB_LABEL_ADD; cmd.board_id=board; cmd.as.label.name=SLICE("Label");
    assert(cb_store_execute(store,&cmd,&result)==CB_OK && result.sequence==3); memcpy(label,result.primary_id,33); cb_commit_result_free(&result);
    const char *labels[]={label};
    memset(&cmd,0,sizeof(cmd)); cmd.kind=CB_CARD_CREATE; cmd.board_id=board; cmd.as.card_create.column_id=first;
    cmd.as.card_create.title=SLICE("Task"); cmd.as.card_create.description=SLICE(""); cmd.as.card_create.labels=labels; cmd.as.card_create.label_count=1;
    assert(cb_store_execute(store,&cmd,&result)==CB_OK && result.sequence==4); memcpy(card,result.primary_id,33); cb_commit_result_free(&result);
    memset(&cmd,0,sizeof(cmd)); cmd.kind=CB_LABEL_DELETE; cmd.board_id=board; cmd.entity_id=label;
    assert(cb_store_execute(store,&cmd,&result)==CB_OK && !result.no_op && result.sequence==5); cb_commit_result_free(&result);
    char *before=whole_state(store);
    cb_sim_fs_crash(sim); cb_store_abort(store->core); free(store); store=NULL;
    assert(cb_store_open(fs,&opts,&store)==CB_OK); char *after=whole_state(store); assert(!strcmp(before,after)); free(before); free(after);
    q.kind=CB_GET_BOARD; q.id=board; assert(cb_store_query(store,&q,&qr)==CB_OK && qr.sequence==5);
    doc=yyjson_read(qr.json,qr.length,0); assert(doc); yyjson_val *root=yyjson_doc_get_root(doc);
    columns=yyjson_obj_get(root,"columns"); assert(yyjson_arr_size(columns)==3);
    assert(yyjson_equals_str(yyjson_obj_get(yyjson_arr_get(columns,0),"id"),last));
    assert(yyjson_equals_str(yyjson_obj_get(yyjson_arr_get(columns,1),"id"),first));
    assert(yyjson_arr_size(yyjson_obj_get(root,"labels"))==0);
    yyjson_doc_free(doc); cb_query_result_free(&qr);
    memset(&q,0,sizeof(q)); q.kind=CB_GET_CARD; q.id=card; assert(cb_store_query(store,&q,&qr)==CB_OK && qr.sequence==5);
    doc=yyjson_read(qr.json,qr.length,0); assert(doc); root=yyjson_doc_get_root(doc);
    assert(yyjson_arr_size(yyjson_obj_get(root,"labels"))==0 && yyjson_get_uint(yyjson_obj_get(root,"revision"))==2);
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
    cb_sim_fs_destroy(sim); structural_roundtrip(); label_updates(); malformed_snapshot_and_entry(); optional_fields(); corrupt_replay_and_version(); command_boundaries(); return 0;
}

