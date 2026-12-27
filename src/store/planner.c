#include "planner.h"
#include "commit.h"
#include "validation.h"
#include "canban/journal.h"
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

struct cb_plan { cb_state *candidate; char *payload; size_t size; char primary[33]; int no_op; const cb_store_core *origin; uint64_t base_sequence; };
typedef struct builder { yyjson_mut_doc *doc; yyjson_mut_val *changes; } builder;
static yyjson_val *find_board(const cb_state *state,const char *id)
{
    for (size_t i=0;i<cb_state_board_count(state);++i) {
        yyjson_val *v=cb_state_board_at(state,i);
        if (!strcmp(yyjson_get_str(yyjson_obj_get(v,"id")),id)) return v;
    }
    return NULL;
}
static int valid_id(const char *id) { return id && strlen(id)==32 && cb_valid_id(id,32); }
static int id_used(const cb_state *s,const char *id)
{
    for (size_t i=0;i<cb_state_board_count(s);++i) {
        yyjson_val *b=cb_state_board_at(s,i);
        if (!strcmp(yyjson_get_str(yyjson_obj_get(b,"id")),id)) return 1;
        const char *keys[]={"columns","labels"};
        for (size_t k=0;k<2;++k) {
            yyjson_val *a=yyjson_obj_get(b,keys[k]),*v; size_t j,n;
            yyjson_arr_foreach(a,j,n,v) if (!strcmp(yyjson_get_str(yyjson_obj_get(v,"id")),id)) return 1;
        }
    }
    for (size_t i=0;i<cb_state_card_count(s);++i) {
        yyjson_val *c=cb_state_card_at(s,i);
        if (!strcmp(yyjson_get_str(yyjson_obj_get(c,"id")),id)) return 1;
        yyjson_val *a=yyjson_obj_get(c,"checklist"),*v; size_t j,n;
        if (a) yyjson_arr_foreach(a,j,n,v) if (!strcmp(yyjson_get_str(yyjson_obj_get(v,"id")),id)) return 1;
    }
    return 0;
}
static cb_plan_status make_id(const cb_state *s,cb_random_fn random,void *ctx,
                               const char previous[][33],size_t count,char out[33])
{
    static const char hex[]="0123456789abcdef";
    for (unsigned attempt=0;attempt<32;++attempt) {
        unsigned char bytes[16]; if (random(ctx,bytes,sizeof(bytes))!=CB_FS_OK) return CB_PLAN_IO;
        for (size_t i=0;i<16;++i) { out[2*i]=hex[bytes[i]>>4]; out[2*i+1]=hex[bytes[i]&15]; } out[32]=0;
        int used=id_used(s,out); for (size_t i=0;i<count && !used;++i) used=!strcmp(previous[i],out);
        if (!used) return CB_PLAN_OK;
    }
    return CB_PLAN_EXHAUSTED;
}
static int equal_slice(yyjson_val *v,cb_slice s)
{ return yyjson_is_str(v) && yyjson_get_len(v)==s.length && !memcmp(yyjson_get_str(v),s.data,s.length); }
static int equal_prefix(yyjson_val *v,cb_slice s)
{
    if (!yyjson_is_str(v) || yyjson_get_len(v)!=s.length) return 0;
    const char *p=yyjson_get_str(v);
    for (size_t i=0;i<s.length;++i) {
        unsigned char a=(unsigned char)p[i],b=(unsigned char)s.data[i];
        if (a>='A'&&a<='Z') a=(unsigned char)(a-'A'+'a');
        if (b>='A'&&b<='Z') b=(unsigned char)(b-'A'+'a');
        if (a!=b) return 0;
    }
    return 1;
}
static int builder_init(builder *b)
{
    b->doc=yyjson_mut_doc_new(NULL); if (!b->doc) return 0;
    yyjson_mut_val *root=yyjson_mut_obj(b->doc); b->changes=yyjson_mut_arr(b->doc);
    if (!root || !b->changes || !yyjson_mut_obj_add_val(b->doc,root,"changes",b->changes)) {
        yyjson_mut_doc_free(b->doc); b->doc=NULL; return 0;
    }
    yyjson_mut_doc_set_root(b->doc,root); return 1;
}
static int add_change(builder *b,int card,int deletion,const char *board,const char *id,yyjson_mut_val *image)
{
    yyjson_mut_val *v=yyjson_mut_obj(b->doc); if (!v) return 0;
    if (!yyjson_mut_obj_add_strcpy(b->doc,v,"type",card?"card":"board") ||
        !yyjson_mut_obj_add_strcpy(b->doc,v,"action",deletion?"delete":"put") ||
        !yyjson_mut_obj_add_strcpy(b->doc,v,"board_id",board) ||
        (card && !yyjson_mut_obj_add_strcpy(b->doc,v,"card_id",id)) ||
        (!deletion && !yyjson_mut_obj_add_val(b->doc,v,"image",image))) return 0;
    return yyjson_mut_arr_append(b->changes,v);
}
static cb_plan_status finish(const cb_store_core *store,builder *b,const char *id,cb_plan **out)
{
    cb_plan_status status=CB_PLAN_NO_MEMORY; cb_plan *plan=calloc(1,sizeof(*plan));
    if (!plan) goto done;
    plan->payload=yyjson_mut_write(b->doc,0,&plan->size);
    if (!plan->payload) goto fail;
    if (plan->size>CB_JOURNAL_MAX_PAYLOAD) { status=CB_PLAN_TOO_LARGE; goto fail; }
    plan->candidate=cb_state_clone(store->state); if (!plan->candidate) goto fail;
    cb_state_status s=cb_state_apply_json(plan->candidate,plan->payload,plan->size);
    if (s==CB_STATE_VALID) s=cb_state_validate_all(plan->candidate);
    if (s!=CB_STATE_VALID) { status=s==CB_STATE_NO_MEMORY?CB_PLAN_NO_MEMORY:CB_PLAN_INVALID; goto fail; }
    memcpy(plan->primary,id,33); plan->origin=store; plan->base_sequence=store->writer.sequence;
    *out=plan; status=CB_PLAN_OK; goto done;
fail:
    cb_plan_destroy(plan);
done:
    yyjson_mut_doc_free(b->doc); b->doc=NULL; return status;
}
static cb_plan_status make_noop(const cb_store_core *store,const char *id,cb_plan **out)
{
    cb_plan *p=calloc(1,sizeof(*p)); if (!p) return CB_PLAN_NO_MEMORY;
    p->no_op=1; p->origin=store; p->base_sequence=store->writer.sequence;
    memcpy(p->primary,id,33); *out=p; return CB_PLAN_OK;
}
static int put_slice(yyjson_mut_doc *d,yyjson_mut_val *obj,const char *key,cb_slice value)
{
    yyjson_mut_val *k=yyjson_mut_strcpy(d,key),*v=yyjson_mut_strncpy(d,value.data,value.length);
    return k && v && yyjson_mut_obj_put(obj,k,v);
}
static int put_uint(yyjson_mut_doc *d,yyjson_mut_val *obj,const char *key,uint64_t value)
{
    yyjson_mut_val *k=yyjson_mut_strcpy(d,key),*v=yyjson_mut_uint(d,value);
    return k && v && yyjson_mut_obj_put(obj,k,v);
}
cb_plan_status cb_plan_board_create(const cb_store_core *store,cb_random_fn random,void *ctx,
                                     cb_slice prefix,cb_slice name,cb_slice description,cb_plan **out)
{
    if (out) *out=NULL;
    if (!out || !store || !store->state || !random || !cb_valid_prefix(prefix.data,prefix.length) ||
        !cb_valid_text(name.data,name.length,512,0,0) || !cb_valid_text(description.data,description.length,256u*1024u,1,1)) return CB_PLAN_INVALID;
    const cb_state *state=store->state;
    for (size_t i=0;i<cb_state_board_count(state);++i)
        if (equal_prefix(yyjson_obj_get(cb_state_board_at(state,i),"prefix"),prefix)) return CB_PLAN_EXISTS;
    char ids[4][33];
    for (size_t i=0;i<4;++i) {
        cb_plan_status s=make_id(state,random,ctx,(const char (*)[33])ids,i,ids[i]); if (s!=CB_PLAN_OK) return s;
    }
    builder b={0}; if (!builder_init(&b)) return CB_PLAN_NO_MEMORY;
    yyjson_mut_val *image=yyjson_mut_obj(b.doc),*columns=yyjson_mut_arr(b.doc),*labels=yyjson_mut_arr(b.doc);
    int ok=image && columns && labels && yyjson_mut_obj_add_strcpy(b.doc,image,"id",ids[0]) &&
        put_slice(b.doc,image,"prefix",prefix) && put_slice(b.doc,image,"name",name) && put_slice(b.doc,image,"description",description) &&
        yyjson_mut_obj_add_uint(b.doc,image,"revision",1) && yyjson_mut_obj_add_uint(b.doc,image,"next_card_number",1) &&
        yyjson_mut_obj_add_val(b.doc,image,"columns",columns) && yyjson_mut_obj_add_val(b.doc,image,"labels",labels);
    const char *defaults[]={"Backlog","In progress","Done"};
    for (size_t i=0;i<3 && ok;++i) {
        yyjson_mut_val *column=yyjson_mut_obj(b.doc);
        ok=column && yyjson_mut_obj_add_strcpy(b.doc,column,"id",ids[i+1]) &&
           yyjson_mut_obj_add_strcpy(b.doc,column,"name",defaults[i]) && yyjson_mut_arr_append(columns,column);
    }
    if (!ok || !add_change(&b,0,0,ids[0],NULL,image)) { yyjson_mut_doc_free(b.doc); return CB_PLAN_NO_MEMORY; }
    return finish(store,&b,ids[0],out);
}
cb_plan_status cb_plan_board_update(const cb_store_core *store,const char *id,cb_expected_revision expected,
                                     const cb_slice *name,const cb_slice *description,cb_plan **out,uint64_t *actual)
{
    if (out) *out=NULL;
    if (actual) *actual=0;
    if (!out || !actual || !store || !store->state || !valid_id(id) || (expected.present!=0 && expected.present!=1) ||
        (name && !cb_valid_text(name->data,name->length,512,0,0)) ||
        (description && !cb_valid_text(description->data,description->length,256u*1024u,1,1))) return CB_PLAN_INVALID;
    const cb_state *state=store->state;
    yyjson_val *board=find_board(state,id); if (!board) return CB_PLAN_NOT_FOUND;
    uint64_t revision=yyjson_get_uint(yyjson_obj_get(board,"revision")); *actual=revision;
    if (expected.present && expected.value!=revision) return CB_PLAN_CONFLICT;
    int changed=(name && !equal_slice(yyjson_obj_get(board,"name"),*name)) ||
                (description && !equal_slice(yyjson_obj_get(board,"description"),*description));
    if (!changed) return make_noop(store,id,out);
    if (revision==CB_JOURNAL_MAX_SEQUENCE) return CB_PLAN_EXHAUSTED;
    builder b={0}; if (!builder_init(&b)) return CB_PLAN_NO_MEMORY;
    yyjson_mut_val *image=yyjson_val_mut_copy(b.doc,board);
    int ok=image && (!name || put_slice(b.doc,image,"name",*name)) &&
           (!description || put_slice(b.doc,image,"description",*description)) && put_uint(b.doc,image,"revision",revision+1);
    if (!ok || !add_change(&b,0,0,id,NULL,image)) { yyjson_mut_doc_free(b.doc); return CB_PLAN_NO_MEMORY; }
    return finish(store,&b,id,out);
}
cb_plan_status cb_plan_board_delete(const cb_store_core *store,const char *id,cb_expected_revision expected,
                                     cb_plan **out,uint64_t *actual)
{
    if (out) *out=NULL;
    if (actual) *actual=0;
    if (!out || !actual || !store || !store->state || !valid_id(id) || (expected.present!=0 && expected.present!=1)) return CB_PLAN_INVALID;
    const cb_state *state=store->state;
    yyjson_val *board=find_board(state,id); if (!board) return CB_PLAN_NOT_FOUND;
    *actual=yyjson_get_uint(yyjson_obj_get(board,"revision"));
    if (expected.present && expected.value!=*actual) return CB_PLAN_CONFLICT;
    builder b={0}; if (!builder_init(&b)) return CB_PLAN_NO_MEMORY;
    for (size_t i=0;i<cb_state_card_count(state);++i) {
        yyjson_val *c=cb_state_card_at(state,i);
        if (!strcmp(yyjson_get_str(yyjson_obj_get(c,"board_id")),id) &&
            !add_change(&b,1,1,id,yyjson_get_str(yyjson_obj_get(c,"id")),NULL)) {
            yyjson_mut_doc_free(b.doc); return CB_PLAN_NO_MEMORY;
        }
    }
    if (!add_change(&b,0,1,id,NULL,NULL)) { yyjson_mut_doc_free(b.doc); return CB_PLAN_NO_MEMORY; }
    return finish(store,&b,id,out);
}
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
void cb_plan_destroy(cb_plan *plan)
{ if (plan) { cb_state_destroy(plan->candidate); free(plan->payload); free(plan); } }
