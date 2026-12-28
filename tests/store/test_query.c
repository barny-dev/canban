#include "canban/store.h"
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
static void board_create(cb_store *s,cb_slice prefix,char board[33],char first[33],char second[33])
{
    cb_command command={0}; cb_commit_result result;
    command.kind=CB_BOARD_CREATE; command.as.board_create.prefix=prefix; command.as.board_create.name=SLICE("Board"); command.as.board_create.description=SLICE("");
    assert(cb_store_execute(s,&command,&result)==CB_OK); memcpy(board,result.primary_id,33);
    yyjson_doc *doc=yyjson_read(result.primary_json,result.primary_length,0); assert(doc);
    yyjson_val *cols=yyjson_obj_get(yyjson_doc_get_root(doc),"columns");
    memcpy(first,yyjson_get_str(yyjson_obj_get(yyjson_arr_get(cols,0),"id")),33);
    memcpy(second,yyjson_get_str(yyjson_obj_get(yyjson_arr_get(cols,1),"id")),33);
    yyjson_doc_free(doc); cb_commit_result_free(&result);
}
static void card_create(cb_store *s,const char *board,const char *column,cb_slice title,cb_slice desc,
                        const char *label,const cb_slice *assignee,char id[33])
{
    cb_command command={0}; cb_commit_result result; const char *labels[1]={label};
    command.kind=CB_CARD_CREATE; command.board_id=board; command.as.card_create.column_id=column;
    command.as.card_create.title=title; command.as.card_create.description=desc; command.as.card_create.assignee=assignee;
    if (label) { command.as.card_create.labels=labels; command.as.card_create.label_count=1; }
    assert(cb_store_execute(s,&command,&result)==CB_OK); memcpy(id,result.primary_id,33); cb_commit_result_free(&result);
}
static size_t query(cb_store *s,cb_query *q,const char **expected,size_t expected_count)
{
    cb_query_result result; assert(cb_store_query(s,q,&result)==CB_OK);
    yyjson_doc *doc=yyjson_read(result.json,result.length,0); assert(doc); yyjson_val *arr=yyjson_doc_get_root(doc);
    size_t n=yyjson_arr_size(arr); assert(n==expected_count);
    for (size_t i=0;i<n;++i) assert(yyjson_equals_str(yyjson_obj_get(yyjson_arr_get(arr,i),"id"),expected[i]));
    yyjson_doc_free(doc); cb_query_result_free(&result); return n;
}
int main(void)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim); context c={0};
    cb_store_options opts={random_id,&c,clock_now,NULL,monotonic,NULL}; cb_store *store=NULL;
    assert(cb_store_create(fs,&opts,&store)==CB_OK);
    char a[33],a1[33],a2[33],b[33],b1[33],b2[33],label[33],id1[33],id2[33],id3[33];
    board_create(store,SLICE("AA"),a,a1,a2); board_create(store,SLICE("BB"),b,b1,b2);
    cb_command cmd={0}; cb_commit_result result; cmd.kind=CB_LABEL_ADD; cmd.board_id=a; cmd.expected=(cb_expected_revision){1,1}; cmd.as.label.name=SLICE("Review");
    assert(cb_store_execute(store,&cmd,&result)==CB_OK); memcpy(label,result.primary_id,33); cb_commit_result_free(&result);
    cb_slice alice=SLICE("Alice");
    card_create(store,a,a2,SLICE("Later"),SLICE(""),NULL,&alice,id2);
    card_create(store,b,b1,SLICE("Other"),SLICE(""),NULL,NULL,id3);
    card_create(store,a,a1,SLICE("First"),SLICE("needs review"),label,&alice,id1);
    cb_query q={0}; q.kind=CB_LIST_CARDS; const char *all[]={id1,id2,id3}; query(store,&q,all,3);
    q.label_id=label; const char *only[]={id1}; query(store,&q,only,1); q.label_id=NULL;
    q.assignee=&alice; const char *assigned[]={id1,id2}; query(store,&q,assigned,2); q.assignee=NULL;
    cb_slice search=SLICE("review"); q.search=&search; query(store,&q,only,1);
    search=SLICE("Review"); query(store,&q,NULL,0); q.search=NULL;
    q.board_id=b; const char *other[]={id3}; query(store,&q,other,1);
    q.board_id=a; q.column_id=a2; const char *column_only[]={id2}; query(store,&q,column_only,1);
    q.column_id=a1; q.assignee=&alice; q.label_id=label; query(store,&q,only,1);
    q.label_id=NULL; q.assignee=NULL; q.column_id=NULL; q.board_id=NULL;
    memset(&q,0,sizeof(q)); q.kind=CB_GET_CARD; q.id=id1;
    cb_query_result retained; assert(cb_store_query(store,&q,&retained)==CB_OK);
    char *copy=malloc(retained.length+1); assert(copy);
    memcpy(copy,retained.json,retained.length); copy[retained.length]='\0';
    memset(&cmd,0,sizeof(cmd)); cmd.kind=CB_CARD_UPDATE; cmd.entity_id=id1;
    cmd.expected=(cb_expected_revision){1,1}; cb_slice changed=SLICE("Changed"); cmd.as.card_update.title=&changed;
    assert(cb_store_execute(store,&cmd,&result)==CB_OK); cb_commit_result_free(&result);
    assert(!memcmp(copy,retained.json,retained.length));
    cb_query_result current; assert(cb_store_query(store,&q,&current)==CB_OK);
    assert(current.sequence>retained.sequence && strcmp(copy,current.json));
    free(copy); cb_query_result_free(&retained); cb_query_result_free(&current);
    assert(cb_store_close(store)==CB_OK); cb_sim_fs_destroy(sim); return 0;
}

