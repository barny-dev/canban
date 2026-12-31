#include "planner.h"
#include "validation.h"
#include "ordering.h"
#include "entity.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <yyjson.h>

typedef int (*cb_domain_random_fn)(void *,char [33]);
typedef int (*cb_domain_clock_fn)(void *,char [21]);

static size_t cb_domain_view_board_count(const cb_domain_view *v) { return v->board_count(v->ctx); }
static size_t cb_domain_view_card_count(const cb_domain_view *v) { return v->card_count(v->ctx); }
static yyjson_val *cb_domain_view_board_at(const cb_domain_view *v,size_t i) { return v->board_at(v->ctx,i); }
static yyjson_val *cb_domain_view_card_at(const cb_domain_view *v,size_t i) { return v->card_at(v->ctx,i); }
static yyjson_val *cb_domain_view_find_board(const cb_domain_view *v,const char *id)
{ for (size_t i=0;i<cb_domain_view_board_count(v);++i) { yyjson_val *b=cb_domain_view_board_at(v,i); if (yyjson_equals_str(yyjson_obj_get(b,"id"),id)) return b; } return NULL; }
static yyjson_val *cb_domain_view_find_card(const cb_domain_view *v,const char *id)
{ for (size_t i=0;i<cb_domain_view_card_count(v);++i) { yyjson_val *c=cb_domain_view_card_at(v,i); if (yyjson_equals_str(yyjson_obj_get(c,"id"),id)) return c; } return NULL; }
static int read_clock(cb_domain_clock_fn clock,void *ctx,char now[21]);
static int later_timestamp(const char now[21],yyjson_val *card,char out[31]);
typedef struct builder { yyjson_mut_doc *doc; cb_planned_change *changes; size_t count,capacity; } builder;
static yyjson_val *find_board(const cb_domain_view *state,const char *id)
{ return cb_domain_view_find_board(state,id); }
static int valid_id(const char *id) { return id && strlen(id)==32 && cb_valid_id(id,32); }
static int id_used(const cb_domain_view *s,const char *id)
{
    for (size_t i=0;i<cb_domain_view_board_count(s);++i) {
        yyjson_val *b=cb_domain_view_board_at(s,i);
        if (!strcmp(yyjson_get_str(yyjson_obj_get(b,"id")),id)) return 1;
        const char *keys[]={"columns","labels"};
        for (size_t k=0;k<2;++k) {
            yyjson_val *a=yyjson_obj_get(b,keys[k]),*v; size_t j,n;
            yyjson_arr_foreach(a,j,n,v) if (!strcmp(yyjson_get_str(yyjson_obj_get(v,"id")),id)) return 1;
        }
    }
    for (size_t i=0;i<cb_domain_view_card_count(s);++i) {
        yyjson_val *c=cb_domain_view_card_at(s,i);
        if (!strcmp(yyjson_get_str(yyjson_obj_get(c,"id")),id)) return 1;
        yyjson_val *a=yyjson_obj_get(c,"checklist"),*v; size_t j,n;
        if (a) yyjson_arr_foreach(a,j,n,v) if (!strcmp(yyjson_get_str(yyjson_obj_get(v,"id")),id)) return 1;
    }
    return 0;
}
static cb_plan_status make_id(const cb_domain_view *s,cb_domain_random_fn random,void *ctx,
                               const char previous[][33],size_t count,char out[33])
{
    for (unsigned attempt=0;attempt<32;++attempt) {
        if (random(ctx,out)!=0) return CB_PLAN_IO;
        if (out[32]!='\0' || !cb_valid_id(out,32)) return CB_PLAN_INVALID;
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
    b->doc=yyjson_mut_doc_new(NULL); return b->doc!=NULL;
}
static void builder_free(builder *b)
{ yyjson_mut_doc_free(b->doc); free(b->changes); b->doc=NULL; b->changes=NULL; }
static int add_change(builder *b,int card,int deletion,const char *board,const char *id,yyjson_mut_val *image)
{
    if (b->count==b->capacity) {
        if (b->capacity>SIZE_MAX/2/sizeof(*b->changes)) return 0;
        size_t cap=b->capacity?b->capacity*2:8;
        cb_planned_change *items=realloc(b->changes,cap*sizeof(*items));
        if (!items) return 0;
        b->changes=items; b->capacity=cap;
    }
    cb_planned_change *v=&b->changes[b->count++];
    v->is_card=card; v->is_delete=deletion; memcpy(v->board_id,board,33);
    if (card) memcpy(v->card_id,id,33); else v->card_id[0]='\0';
    v->image=image; return 1;
}
static cb_plan_status finish(const cb_domain_view *store,builder *b,const char *id,cb_domain_plan **out)
{
    cb_domain_plan *plan=calloc(1,sizeof(*plan));
    if (!plan) { builder_free(b); return CB_PLAN_NO_MEMORY; }
    plan->images=b->doc; plan->changes=b->changes; plan->change_count=b->count;
    b->doc=NULL; b->changes=NULL;
    memcpy(plan->primary,id,33); (void)store;
    *out=plan; return CB_PLAN_OK;
}
static cb_plan_status make_noop(const cb_domain_view *store,const char *id,cb_domain_plan **out)
{
    cb_domain_plan *p=calloc(1,sizeof(*p)); if (!p) return CB_PLAN_NO_MEMORY;
    p->no_op=1; (void)store;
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
static cb_plan_status cb_domain_plan_board_create(const cb_domain_view *store,cb_domain_random_fn random,void *ctx,
                                     cb_slice prefix,cb_slice name,cb_slice description,cb_domain_plan **out)
{
    if (out) *out=NULL;
    if (!out || !store || !random || !cb_valid_prefix(prefix.data,prefix.length) ||
        !cb_valid_text(name.data,name.length,512,0,0) || !cb_valid_text(description.data,description.length,256u*1024u,1,1)) return CB_PLAN_INVALID;
    const cb_domain_view *state=store;
    for (size_t i=0;i<cb_domain_view_board_count(state);++i)
        if (equal_prefix(yyjson_obj_get(cb_domain_view_board_at(state,i),"prefix"),prefix)) return CB_PLAN_EXISTS;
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
    if (!ok || !add_change(&b,0,0,ids[0],NULL,image)) { builder_free(&b); return CB_PLAN_NO_MEMORY; }
    return finish(store,&b,ids[0],out);
}
static cb_plan_status cb_domain_plan_board_update(const cb_domain_view *store,const char *id,cb_expected_revision expected,
                                     const cb_slice *name,const cb_slice *description,cb_domain_plan **out,uint64_t *actual)
{
    if (out) *out=NULL;
    if (actual) *actual=0;
    if (!out || !actual || !store || !valid_id(id) || (expected.present!=0 && expected.present!=1) ||
        (name && !cb_valid_text(name->data,name->length,512,0,0)) ||
        (description && !cb_valid_text(description->data,description->length,256u*1024u,1,1))) return CB_PLAN_INVALID;
    const cb_domain_view *state=store;
    yyjson_val *board=find_board(state,id); if (!board) return CB_PLAN_NOT_FOUND;
    uint64_t revision=yyjson_get_uint(yyjson_obj_get(board,"revision")); *actual=revision;
    if (expected.present && expected.value!=revision) return CB_PLAN_CONFLICT;
    int changed=(name && !equal_slice(yyjson_obj_get(board,"name"),*name)) ||
                (description && !equal_slice(yyjson_obj_get(board,"description"),*description));
    if (!changed) return make_noop(store,id,out);
    if (revision==CB_POSITION_MAX) return CB_PLAN_EXHAUSTED;
    builder b={0}; if (!builder_init(&b)) return CB_PLAN_NO_MEMORY;
    yyjson_mut_val *image=yyjson_val_mut_copy(b.doc,board);
    int ok=image && (!name || put_slice(b.doc,image,"name",*name)) &&
           (!description || put_slice(b.doc,image,"description",*description)) && put_uint(b.doc,image,"revision",revision+1);
    if (!ok || !add_change(&b,0,0,id,NULL,image)) { builder_free(&b); return CB_PLAN_NO_MEMORY; }
    return finish(store,&b,id,out);
}
static cb_plan_status cb_domain_plan_board_delete(const cb_domain_view *store,const char *id,cb_expected_revision expected,
                                     cb_domain_plan **out,uint64_t *actual)
{
    if (out) *out=NULL;
    if (actual) *actual=0;
    if (!out || !actual || !store || !valid_id(id) || (expected.present!=0 && expected.present!=1)) return CB_PLAN_INVALID;
    const cb_domain_view *state=store;
    yyjson_val *board=find_board(state,id); if (!board) return CB_PLAN_NOT_FOUND;
    *actual=yyjson_get_uint(yyjson_obj_get(board,"revision"));
    if (expected.present && expected.value!=*actual) return CB_PLAN_CONFLICT;
    builder b={0}; if (!builder_init(&b)) return CB_PLAN_NO_MEMORY;
    for (size_t i=0;i<cb_domain_view_card_count(state);++i) {
        yyjson_val *c=cb_domain_view_card_at(state,i);
        if (!strcmp(yyjson_get_str(yyjson_obj_get(c,"board_id")),id) &&
            !add_change(&b,1,1,id,yyjson_get_str(yyjson_obj_get(c,"id")),NULL)) {
            builder_free(&b); return CB_PLAN_NO_MEMORY;
        }
    }
    if (!add_change(&b,0,1,id,NULL,NULL)) { builder_free(&b); return CB_PLAN_NO_MEMORY; }
    return finish(store,&b,id,out);
}
void cb_domain_plan_destroy(cb_domain_plan *plan)
{ if (plan) { yyjson_mut_doc_free(plan->images); free(plan->changes); free(plan); } }

static cb_plan_status board_target(const cb_domain_view *store,const char *id,cb_expected_revision expected,
                                    cb_domain_plan **out,uint64_t *actual,yyjson_val **board)
{
    if (out) *out=NULL;
    if (actual) *actual=0;
    if (board) *board=NULL;
    if (!store || !valid_id(id) || !out || !actual || !board ||
        (expected.present!=0 && expected.present!=1)) return CB_PLAN_INVALID;
    *board=find_board(store,id); if (!*board) return CB_PLAN_NOT_FOUND;
    *actual=yyjson_get_uint(yyjson_obj_get(*board,"revision"));
    if (expected.present && expected.value!=*actual) return CB_PLAN_CONFLICT;
    return CB_PLAN_OK;
}
static size_t array_index(yyjson_val *array,const char *id)
{
    yyjson_val *item; size_t i,n;
    yyjson_arr_foreach(array,i,n,item) if (!strcmp(yyjson_get_str(yyjson_obj_get(item,"id")),id)) return i;
    return yyjson_arr_size(array);
}
static int name_taken(yyjson_val *array,cb_slice name,const char *except)
{
    yyjson_val *item; size_t i,n;
    yyjson_arr_foreach(array,i,n,item) {
        if (except && !strcmp(yyjson_get_str(yyjson_obj_get(item,"id")),except)) continue;
        if (equal_slice(yyjson_obj_get(item,"name"),name)) return 1;
    }
    return 0;
}
static size_t cards_in_column(const cb_domain_view *state,const char *board,const char *column)
{
    size_t count=0;
    for (size_t i=0;i<cb_domain_view_card_count(state);++i) {
        yyjson_val *c=cb_domain_view_card_at(state,i);
        if (!strcmp(yyjson_get_str(yyjson_obj_get(c,"board_id")),board) &&
            !strcmp(yyjson_get_str(yyjson_obj_get(c,"column_id")),column)) ++count;
    }
    return count;
}
static int put_limit(yyjson_mut_doc *doc,yyjson_mut_val *object,uint64_t limit)
{
    yyjson_mut_val *key=yyjson_mut_strcpy(doc,"wip_limit"), *v=limit?yyjson_mut_uint(doc,limit):yyjson_mut_null(doc);
    return key && v && yyjson_mut_obj_put(object,key,v);
}
static cb_plan_status check_anchor(yyjson_val *array,cb_position_anchor anchor,const char *moving,size_t *position)
{
    if (anchor.before && anchor.after) return CB_PLAN_INVALID;
    const char *id=anchor.before?anchor.before:anchor.after;
    if (!id) { *position=yyjson_arr_size(array); return CB_PLAN_OK; }
    if (!valid_id(id) || (moving && !strcmp(id,moving))) return CB_PLAN_INVALID;
    size_t index=array_index(array,id); if (index==yyjson_arr_size(array)) return CB_PLAN_NOT_FOUND;
    *position=index+(anchor.after?1u:0u); return CB_PLAN_OK;
}
static cb_plan_status cb_domain_plan_column_add(const cb_domain_view *store,cb_domain_random_fn random,void *ctx,
    const char *board_id,cb_expected_revision expected,cb_slice name,uint64_t limit,
    cb_position_anchor anchor,cb_domain_plan **out,uint64_t *actual)
{
    yyjson_val *board; cb_plan_status s=board_target(store,board_id,expected,out,actual,&board);
    if (s!=CB_PLAN_OK) return s;
    if (!random || !cb_valid_text(name.data,name.length,512,0,0) || limit>CB_POSITION_MAX) return CB_PLAN_INVALID;
    yyjson_val *columns=yyjson_obj_get(board,"columns"); size_t pos;
    if (yyjson_arr_size(columns)>=64) return CB_PLAN_TOO_LARGE;
    if (name_taken(columns,name,NULL)) return CB_PLAN_EXISTS;
    s=check_anchor(columns,anchor,NULL,&pos); if (s!=CB_PLAN_OK) return s;
    if (*actual==CB_POSITION_MAX) return CB_PLAN_EXHAUSTED;
    char id[33]; s=make_id(store,random,ctx,NULL,0,id); if (s!=CB_PLAN_OK) return s;
    builder b={0}; if (!builder_init(&b)) return CB_PLAN_NO_MEMORY;
    yyjson_mut_val *image=yyjson_val_mut_copy(b.doc,board),*column=yyjson_mut_obj(b.doc);
    yyjson_mut_val *arr=image?yyjson_mut_obj_get(image,"columns"):NULL;
    int ok=image && column && arr && yyjson_mut_obj_add_strcpy(b.doc,column,"id",id) &&
        put_slice(b.doc,column,"name",name) && put_limit(b.doc,column,limit) &&
        yyjson_mut_arr_insert(arr,column,pos) && put_uint(b.doc,image,"revision",*actual+1);
    if (!ok || !add_change(&b,0,0,board_id,NULL,image)) { builder_free(&b); return CB_PLAN_NO_MEMORY; }
    return finish(store,&b,id,out);
}
static cb_plan_status cb_domain_plan_column_update(const cb_domain_view *store,const char *board_id,const char *column_id,
    cb_expected_revision expected,const cb_slice *name,cb_limit_update limit,cb_domain_plan **out,uint64_t *actual)
{
    yyjson_val *board; cb_plan_status s=board_target(store,board_id,expected,out,actual,&board);
    if (s!=CB_PLAN_OK) return s;
    if (!valid_id(column_id) || (name && !cb_valid_text(name->data,name->length,512,0,0)) ||
        (limit.present!=0 && limit.present!=1) || (limit.present && limit.value>CB_POSITION_MAX)) return CB_PLAN_INVALID;
    yyjson_val *columns=yyjson_obj_get(board,"columns"); size_t index=array_index(columns,column_id);
    if (index==yyjson_arr_size(columns)) return CB_PLAN_NOT_FOUND;
    yyjson_val *column=yyjson_arr_get(columns,index),*old=yyjson_obj_get(column,"wip_limit");
    uint64_t old_limit=old && !yyjson_is_null(old)?yyjson_get_uint(old):0;
    if (name && name_taken(columns,*name,column_id)) return CB_PLAN_EXISTS;
    if (limit.present && limit.value && cards_in_column(store,board_id,column_id)>limit.value) return CB_PLAN_WIP_LIMIT;
    if ((!name || equal_slice(yyjson_obj_get(column,"name"),*name)) && (!limit.present || limit.value==old_limit)) return make_noop(store,column_id,out);
    if (*actual==CB_POSITION_MAX) return CB_PLAN_EXHAUSTED;
    builder b={0}; if (!builder_init(&b)) return CB_PLAN_NO_MEMORY;
    yyjson_mut_val *image=yyjson_val_mut_copy(b.doc,board),*arr=image?yyjson_mut_obj_get(image,"columns"):NULL;
    yyjson_mut_val *item=arr?yyjson_mut_arr_get(arr,index):NULL;
    int ok=item && (!name || put_slice(b.doc,item,"name",*name)) && (!limit.present || put_limit(b.doc,item,limit.value)) && put_uint(b.doc,image,"revision",*actual+1);
    if (!ok || !add_change(&b,0,0,board_id,NULL,image)) { builder_free(&b); return CB_PLAN_NO_MEMORY; }
    return finish(store,&b,column_id,out);
}
static cb_plan_status cb_domain_plan_column_move(const cb_domain_view *store,const char *board_id,const char *column_id,
    cb_expected_revision expected,cb_position_anchor anchor,cb_domain_plan **out,uint64_t *actual)
{
    yyjson_val *board; cb_plan_status s=board_target(store,board_id,expected,out,actual,&board);
    if (s!=CB_PLAN_OK) return s;
    if (!valid_id(column_id)) return CB_PLAN_INVALID;
    yyjson_val *columns=yyjson_obj_get(board,"columns"); size_t old=array_index(columns,column_id),pos;
    if (old==yyjson_arr_size(columns)) return CB_PLAN_NOT_FOUND;
    s=check_anchor(columns,anchor,column_id,&pos); if (s!=CB_PLAN_OK) return s;
    if (old<pos) --pos;
    if (old==pos) return make_noop(store,column_id,out);
    if (*actual==CB_POSITION_MAX) return CB_PLAN_EXHAUSTED;
    builder b={0}; if (!builder_init(&b)) return CB_PLAN_NO_MEMORY;
    yyjson_mut_val *image=yyjson_val_mut_copy(b.doc,board),*arr=image?yyjson_mut_obj_get(image,"columns"):NULL;
    yyjson_mut_val *item=arr?yyjson_mut_arr_remove(arr,old):NULL;
    int ok=item && yyjson_mut_arr_insert(arr,item,pos) && put_uint(b.doc,image,"revision",*actual+1);
    if (!ok || !add_change(&b,0,0,board_id,NULL,image)) { builder_free(&b); return CB_PLAN_NO_MEMORY; }
    return finish(store,&b,column_id,out);
}

static cb_plan_status cb_domain_plan_label_add(const cb_domain_view *store,cb_domain_random_fn random,void *ctx,
    const char *board_id,cb_expected_revision expected,cb_slice name,cb_domain_plan **out,uint64_t *actual)
{
    yyjson_val *board; cb_plan_status s=board_target(store,board_id,expected,out,actual,&board);
    if (s!=CB_PLAN_OK) return s;
    if (!random || !cb_valid_text(name.data,name.length,512,0,0)) return CB_PLAN_INVALID;
    yyjson_val *labels=yyjson_obj_get(board,"labels");
    if (yyjson_arr_size(labels)>=128) return CB_PLAN_TOO_LARGE;
    if (name_taken(labels,name,NULL)) return CB_PLAN_EXISTS;
    if (*actual==CB_POSITION_MAX) return CB_PLAN_EXHAUSTED;
    char id[33]; s=make_id(store,random,ctx,NULL,0,id); if (s!=CB_PLAN_OK) return s;
    builder b={0}; if (!builder_init(&b)) return CB_PLAN_NO_MEMORY;
    yyjson_mut_val *image=yyjson_val_mut_copy(b.doc,board),*label=yyjson_mut_obj(b.doc);
    yyjson_mut_val *arr=image?yyjson_mut_obj_get(image,"labels"):NULL;
    int ok=image && label && arr && yyjson_mut_obj_add_strcpy(b.doc,label,"id",id) &&
        put_slice(b.doc,label,"name",name) && yyjson_mut_arr_append(arr,label) && put_uint(b.doc,image,"revision",*actual+1);
    if (!ok || !add_change(&b,0,0,board_id,NULL,image)) { builder_free(&b); return CB_PLAN_NO_MEMORY; }
    return finish(store,&b,id,out);
}
static cb_plan_status cb_domain_plan_label_update(const cb_domain_view *store,const char *board_id,const char *label_id,
    cb_expected_revision expected,cb_slice name,cb_domain_plan **out,uint64_t *actual)
{
    yyjson_val *board; cb_plan_status s=board_target(store,board_id,expected,out,actual,&board);
    if (s!=CB_PLAN_OK) return s;
    if (!valid_id(label_id) || !cb_valid_text(name.data,name.length,512,0,0)) return CB_PLAN_INVALID;
    yyjson_val *labels=yyjson_obj_get(board,"labels"); size_t index=array_index(labels,label_id);
    if (index==yyjson_arr_size(labels)) return CB_PLAN_NOT_FOUND;
    if (name_taken(labels,name,label_id)) return CB_PLAN_EXISTS;
    if (equal_slice(yyjson_obj_get(yyjson_arr_get(labels,index),"name"),name)) return make_noop(store,label_id,out);
    if (*actual==CB_POSITION_MAX) return CB_PLAN_EXHAUSTED;
    builder b={0}; if (!builder_init(&b)) return CB_PLAN_NO_MEMORY;
    yyjson_mut_val *image=yyjson_val_mut_copy(b.doc,board),*arr=image?yyjson_mut_obj_get(image,"labels"):NULL;
    yyjson_mut_val *item=arr?yyjson_mut_arr_get(arr,index):NULL;
    int ok=item && put_slice(b.doc,item,"name",name) && put_uint(b.doc,image,"revision",*actual+1);
    if (!ok || !add_change(&b,0,0,board_id,NULL,image)) { builder_free(&b); return CB_PLAN_NO_MEMORY; }
    return finish(store,&b,label_id,out);
}
static size_t string_index(yyjson_val *array,const char *value)
{
    yyjson_val *v; size_t i,n;
    yyjson_arr_foreach(array,i,n,v) if (yyjson_equals_str(v,value)) return i;
    return yyjson_arr_size(array);
}
static cb_plan_status cb_domain_plan_label_delete(const cb_domain_view *store,const char *board_id,const char *label_id,
    cb_expected_revision expected,cb_domain_clock_fn clock,void *clock_ctx,cb_domain_plan **out,uint64_t *actual)
{
    yyjson_val *board; cb_plan_status s=board_target(store,board_id,expected,out,actual,&board);
    if (s!=CB_PLAN_OK) return s;
    if (!valid_id(label_id)) return CB_PLAN_INVALID;
    yyjson_val *labels=yyjson_obj_get(board,"labels"); size_t index=array_index(labels,label_id);
    if (index==yyjson_arr_size(labels)) return CB_PLAN_NOT_FOUND;
    if (*actual==CB_POSITION_MAX) return CB_PLAN_EXHAUSTED;
    char now[21]={0}; int have_time=0;
    builder b={0}; if (!builder_init(&b)) return CB_PLAN_NO_MEMORY;
    for (size_t i=0;i<cb_domain_view_card_count(store);++i) {
        yyjson_val *card=cb_domain_view_card_at(store,i);
        if (strcmp(yyjson_get_str(yyjson_obj_get(card,"board_id")),board_id)) continue;
        yyjson_val *card_labels=yyjson_obj_get(card,"labels"); size_t pos=string_index(card_labels,label_id);
        if (pos==yyjson_arr_size(card_labels)) continue;
        uint64_t revision=yyjson_get_uint(yyjson_obj_get(card,"revision"));
        if (revision==CB_POSITION_MAX) { builder_free(&b); return CB_PLAN_EXHAUSTED; }
        if (!have_time) {
            if (!read_clock(clock,clock_ctx,now)) { builder_free(&b); return CB_PLAN_IO; }
            have_time=1;
        }
        yyjson_mut_val *image=yyjson_val_mut_copy(b.doc,card),*arr=image?yyjson_mut_obj_get(image,"labels"):NULL;
        char stamp[31];
        if (!later_timestamp(now,card,stamp)) { builder_free(&b); return CB_PLAN_EXHAUSTED; }
        cb_slice timestamp={stamp,30};
        int ok=arr && yyjson_mut_arr_remove(arr,pos) && put_uint(b.doc,image,"revision",revision+1) &&
               put_slice(b.doc,image,"updated_at",timestamp);
        const char *card_id=yyjson_get_str(yyjson_obj_get(card,"id"));
        if (!ok || !add_change(&b,1,0,board_id,card_id,image)) { builder_free(&b); return CB_PLAN_NO_MEMORY; }
    }
    yyjson_mut_val *image=yyjson_val_mut_copy(b.doc,board),*arr=image?yyjson_mut_obj_get(image,"labels"):NULL;
    int ok=arr && yyjson_mut_arr_remove(arr,index) && put_uint(b.doc,image,"revision",*actual+1);
    if (!ok || !add_change(&b,0,0,board_id,NULL,image)) { builder_free(&b); return CB_PLAN_NO_MEMORY; }
    return finish(store,&b,label_id,out);
}

typedef struct ordered_card { yyjson_val *image; uint64_t position; const char *id; } ordered_card;
static int ordered_compare(const void *a,const void *b)
{
    const ordered_card *x=a,*y=b;
    if (x->position!=y->position) return (x->position>y->position)-(x->position<y->position);
    return strcmp(x->id,y->id);
}
static cb_plan_status ordered_cards(const cb_domain_view *state,const char *board,const char *column,
                                     const char *exclude,ordered_card **out,size_t *count)
{
    *out=NULL; *count=0; size_t n=cards_in_column(state,board,column);
    if (n>SIZE_MAX/sizeof(ordered_card)) return CB_PLAN_NO_MEMORY;
    ordered_card *cards=n?malloc(n*sizeof(*cards)):NULL;
    if (n && !cards) return CB_PLAN_NO_MEMORY;
    for (size_t i=0;i<cb_domain_view_card_count(state);++i) {
        yyjson_val *c=cb_domain_view_card_at(state,i); const char *id=yyjson_get_str(yyjson_obj_get(c,"id"));
        if (strcmp(yyjson_get_str(yyjson_obj_get(c,"board_id")),board) ||
            strcmp(yyjson_get_str(yyjson_obj_get(c,"column_id")),column) || (exclude && !strcmp(id,exclude))) continue;
        cards[*count]=(ordered_card){c,yyjson_get_uint(yyjson_obj_get(c,"position")),id}; ++*count;
    }
    if (*count) qsort(cards,*count,sizeof(*cards),ordered_compare);
    *out=cards; return CB_PLAN_OK;
}
static int read_clock(cb_domain_clock_fn clock,void *ctx,char now[21])
{
    memset(now,0,21);
    if (!clock || clock(ctx,now)!=0 || now[20]!='\0' || memchr(now,'\0',20) ||
        !cb_valid_date(now,10) || now[10]!='T' || now[13]!=':' || now[16]!=':' || now[19]!='Z') return 0;
    for (size_t i=11;i<19;++i) if (i!=13 && i!=16 && (now[i]<'0' || now[i]>'9')) return 0;
    unsigned h=(unsigned)(now[11]-'0')*10u+(unsigned)(now[12]-'0');
    unsigned m=(unsigned)(now[14]-'0')*10u+(unsigned)(now[15]-'0');
    unsigned sec=(unsigned)(now[17]-'0')*10u+(unsigned)(now[18]-'0');
    return h<24 && m<60 && sec<=60;
}
static int later_timestamp(const char now[21],yyjson_val *card,char out[31])
{
    const char *old=yyjson_get_str(yyjson_obj_get(card,"updated_at"));
    if (!old) return 0;
    if (memcmp(now,old,19)>0) {
        memcpy(out,now,19); memcpy(out+19,".000000000Z",12); return 1;
    }
    char base[20]; memcpy(base,old,19); base[19]=0;
    uint32_t fraction=0; unsigned digits=0;
    if (old[19]=='.') {
        const char *p=old+20;
        while (*p>='0' && *p<='9') { if (digits<9) fraction=fraction*10u+(unsigned)(*p-'0'); ++digits; ++p; }
    }
    while (digits<9) { fraction*=10u; ++digits; }
    if (fraction==999999999u) {
        static const unsigned days[]={31,28,31,30,31,30,31,31,30,31,30,31};
        unsigned y=(unsigned)(base[0]-'0')*1000u+(unsigned)(base[1]-'0')*100u+(unsigned)(base[2]-'0')*10u+(unsigned)(base[3]-'0');
        unsigned mo=(unsigned)(base[5]-'0')*10u+(unsigned)(base[6]-'0');
        unsigned d=(unsigned)(base[8]-'0')*10u+(unsigned)(base[9]-'0');
        unsigned h=(unsigned)(base[11]-'0')*10u+(unsigned)(base[12]-'0');
        unsigned m=(unsigned)(base[14]-'0')*10u+(unsigned)(base[15]-'0');
        unsigned sec=(unsigned)(base[17]-'0')*10u+(unsigned)(base[18]-'0');
        if (sec<59) ++sec;
        else {
            sec=0;
            if (++m==60) { m=0; if (++h==24) { h=0; unsigned limit=days[mo-1]+(mo==2 && y%4==0 && (y%100!=0 || y%400==0));
                if (++d>limit) { d=1; if (++mo==13) { mo=1; if (++y>9999) return 0; } } } }
        }
        if (snprintf(base,sizeof(base),"%04u-%02u-%02uT%02u:%02u:%02u",y,mo,d,h,m,sec)!=19) return 0;
        fraction=0;
    } else ++fraction;
    memcpy(out,base,19);
    return snprintf(out+19,12,".%09uZ",fraction)==11;
}
static int nullable_slice(yyjson_mut_doc *doc,yyjson_mut_val *object,const char *key,const cb_slice *value)
{ return value ? put_slice(doc,object,key,*value) : yyjson_mut_obj_add_null(doc,object,key); }
static int valid_priority(const cb_slice *s)
{
    if (!s) return 1;
    const char *values[]={"low","normal","high","urgent"};
    if (!s->data) return 0;
    for (size_t i=0;i<4;++i) if (s->length==strlen(values[i]) && !memcmp(s->data,values[i],s->length)) return 1;
    return 0;
}
static int add_position_change(builder *b,const char *board,yyjson_val *card,uint64_t position,const char now[21])
{
    uint64_t revision=yyjson_get_uint(yyjson_obj_get(card,"revision"));
    if (revision==CB_POSITION_MAX) return -1;
    char stamp[31]; if (!later_timestamp(now,card,stamp)) return -1;
    yyjson_mut_val *image=yyjson_val_mut_copy(b->doc,card); cb_slice time={stamp,30};
    if (!image || !put_uint(b->doc,image,"position",position) || !put_uint(b->doc,image,"revision",revision+1) ||
        !put_slice(b->doc,image,"updated_at",time) || !add_change(b,1,0,board,yyjson_get_str(yyjson_obj_get(card,"id")),image)) return 0;
    return 1;
}
static cb_plan_status cb_domain_plan_card_create(const cb_domain_view *store,cb_domain_random_fn random,void *random_ctx,
    cb_domain_clock_fn clock,void *clock_ctx,const char *board_id,const cb_card_create_request *request,cb_domain_plan **out)
{
    if (out) *out=NULL;
    if (!out || !store || !valid_id(board_id) || !request || !random ||
        !valid_id(request->column_id) || !cb_valid_text(request->title.data,request->title.length,512,0,0) ||
        !cb_valid_text(request->description.data,request->description.length,256u*1024u,1,1) ||
        (request->assignee && !cb_valid_text(request->assignee->data,request->assignee->length,512,1,0)) ||
        !valid_priority(request->priority) ||
        (request->due_date && !cb_valid_date(request->due_date->data,request->due_date->length)) ||
        request->label_count>128 || (request->label_count && !request->labels)) return CB_PLAN_INVALID;
    yyjson_val *board=find_board(store,board_id); if (!board) return CB_PLAN_NOT_FOUND;
    yyjson_val *columns=yyjson_obj_get(board,"columns"),*labels=yyjson_obj_get(board,"labels");
    size_t index=array_index(columns,request->column_id); if (index==yyjson_arr_size(columns)) return CB_PLAN_NOT_FOUND;
    for (size_t i=0;i<request->label_count;++i) {
        if (!valid_id(request->labels[i]) || array_index(labels,request->labels[i])==yyjson_arr_size(labels)) return CB_PLAN_INVALID;
        for (size_t j=0;j<i;++j) if (!strcmp(request->labels[i],request->labels[j])) return CB_PLAN_INVALID;
    }
    yyjson_val *column=yyjson_arr_get(columns,index),*limit=yyjson_obj_get(column,"wip_limit");
    size_t n=cards_in_column(store,board_id,request->column_id);
    if (limit && !yyjson_is_null(limit) && n>=yyjson_get_uint(limit)) return CB_PLAN_WIP_LIMIT;
    uint64_t number=yyjson_get_uint(yyjson_obj_get(board,"next_card_number")),revision=yyjson_get_uint(yyjson_obj_get(board,"revision"));
    if (number==CB_POSITION_MAX || revision==CB_POSITION_MAX) return CB_PLAN_EXHAUSTED;
    char id[33],now[21]; cb_plan_status status=make_id(store,random,random_ctx,NULL,0,id);
    if (status!=CB_PLAN_OK) return status;
    if (!read_clock(clock,clock_ctx,now)) return CB_PLAN_IO;
    ordered_card *cards=NULL; size_t count=0;
    status=ordered_cards(store,board_id,request->column_id,NULL,&cards,&count); if (status!=CB_PLAN_OK) return status;
    uint64_t previous=count?cards[count-1].position:0;
    int rebalance=previous>CB_POSITION_MAX-1024;
    if (rebalance && count>=CB_POSITION_MAX/1024) { free(cards); return CB_PLAN_EXHAUSTED; }
    uint64_t position=rebalance?((uint64_t)count+1)*1024:previous+1024;
    builder b={0}; if (!builder_init(&b)) { free(cards); return CB_PLAN_NO_MEMORY; }
    if (rebalance) for (size_t i=0;i<count;++i) {
        uint64_t next=((uint64_t)i+1)*1024; if (cards[i].position==next) continue;
        int ok=add_position_change(&b,board_id,cards[i].image,next,now);
        if (ok<=0) { free(cards); builder_free(&b); return ok<0?CB_PLAN_EXHAUSTED:CB_PLAN_NO_MEMORY; }
    }
    free(cards);
    yyjson_mut_val *image=yyjson_mut_obj(b.doc),*card_labels=yyjson_mut_arr(b.doc),*checklist=yyjson_mut_arr(b.doc);
    int ok=image && card_labels && checklist && yyjson_mut_obj_add_strcpy(b.doc,image,"id",id) &&
        yyjson_mut_obj_add_strcpy(b.doc,image,"board_id",board_id) && yyjson_mut_obj_add_uint(b.doc,image,"number",number) &&
        put_slice(b.doc,image,"title",request->title) && put_slice(b.doc,image,"description",request->description) &&
        yyjson_mut_obj_add_strcpy(b.doc,image,"column_id",request->column_id) && yyjson_mut_obj_add_uint(b.doc,image,"position",position) &&
        yyjson_mut_obj_add_val(b.doc,image,"labels",card_labels) && nullable_slice(b.doc,image,"assignee",request->assignee) &&
        nullable_slice(b.doc,image,"priority",request->priority) && nullable_slice(b.doc,image,"due_date",request->due_date) &&
        yyjson_mut_obj_add_strcpy(b.doc,image,"created_at",now) && yyjson_mut_obj_add_strcpy(b.doc,image,"updated_at",now) &&
        yyjson_mut_obj_add_uint(b.doc,image,"revision",1) && yyjson_mut_obj_add_val(b.doc,image,"checklist",checklist);
    for (size_t i=0;i<request->label_count && ok;++i) {
        yyjson_mut_val *label=yyjson_mut_strcpy(b.doc,request->labels[i]); ok=label && yyjson_mut_arr_append(card_labels,label);
    }
    if (!ok || !add_change(&b,1,0,board_id,id,image)) { builder_free(&b); return CB_PLAN_NO_MEMORY; }
    yyjson_mut_val *updated=yyjson_val_mut_copy(b.doc,board);
    if (!updated || !put_uint(b.doc,updated,"revision",revision+1) || !put_uint(b.doc,updated,"next_card_number",number+1) ||
        !add_change(&b,0,0,board_id,NULL,updated)) { builder_free(&b); return CB_PLAN_NO_MEMORY; }
    return finish(store,&b,id,out);
}

static yyjson_val *find_card(const cb_domain_view *state,const char *id)
{ return cb_domain_view_find_card(state,id); }
static cb_plan_status card_target(const cb_domain_view *store,const char *id,cb_expected_revision expected,
                                   cb_domain_plan **out,uint64_t *actual,yyjson_val **card)
{
    if (out) *out=NULL;
    if (actual) *actual=0;
    if (card) *card=NULL;
    if (!store || !valid_id(id) || !out || !actual || !card ||
        (expected.present!=0 && expected.present!=1)) return CB_PLAN_INVALID;
    *card=find_card(store,id); if (!*card) return CB_PLAN_NOT_FOUND;
    *actual=yyjson_get_uint(yyjson_obj_get(*card,"revision"));
    if (expected.present && expected.value!=*actual) return CB_PLAN_CONFLICT;
    return CB_PLAN_OK;
}
static int set_optional(yyjson_mut_doc *doc,yyjson_mut_val *object,const char *key,const cb_slice *value)
{
    if (value) return put_slice(doc,object,key,*value);
    yyjson_mut_val *k=yyjson_mut_strcpy(doc,key),*v=yyjson_mut_null(doc);
    return k && v && yyjson_mut_obj_put(object,k,v);
}
static int optional_equal(yyjson_val *old,const cb_slice *value)
{ return value ? equal_slice(old,*value) : yyjson_is_null(old); }
static int label_list_equal(yyjson_val *array,const char *const *ids,size_t count)
{
    if (yyjson_arr_size(array)!=count) return 0;
    for (size_t i=0;i<count;++i) if (!yyjson_equals_str(yyjson_arr_get(array,i),ids[i])) return 0;
    return 1;
}
static cb_plan_status cb_domain_plan_card_update(const cb_domain_view *store,const char *card_id,cb_expected_revision expected,
    const cb_card_update_request *request,cb_domain_random_fn random,void *random_ctx,cb_domain_clock_fn clock,void *clock_ctx,
    cb_domain_plan **out,uint64_t *actual)
{
    yyjson_val *card; cb_plan_status s=card_target(store,card_id,expected,out,actual,&card);
    if (s!=CB_PLAN_OK) return s;
    if (!request || (request->title && !cb_valid_text(request->title->data,request->title->length,512,0,0)) ||
        (request->description && !cb_valid_text(request->description->data,request->description->length,256u*1024u,1,1)) ||
        (request->labels_present!=0 && request->labels_present!=1) ||
        (request->labels_present && (request->label_count>128 || (request->label_count && !request->labels))) ||
        (request->assignee.present!=0 && request->assignee.present!=1) ||
        (request->priority.present!=0 && request->priority.present!=1) ||
        (request->due_date.present!=0 && request->due_date.present!=1) ||
        (request->checklist_present!=0 && request->checklist_present!=1) ||
        (request->checklist_present && (request->checklist_count>128 || (request->checklist_count && !request->checklist))) ||
        (request->assignee.present && request->assignee.value && !cb_valid_text(request->assignee.value->data,request->assignee.value->length,512,1,0)) ||
        (request->priority.present && !valid_priority(request->priority.value)) ||
        (request->due_date.present && request->due_date.value && !cb_valid_date(request->due_date.value->data,request->due_date.value->length))) return CB_PLAN_INVALID;
    const char *board_id=yyjson_get_str(yyjson_obj_get(card,"board_id")); yyjson_val *board=find_board(store,board_id);
    if (!board) return CB_PLAN_INVALID;
    yyjson_val *defined=yyjson_obj_get(board,"labels");
    if (request->labels_present) for (size_t i=0;i<request->label_count;++i) {
        if (!valid_id(request->labels[i]) || array_index(defined,request->labels[i])==yyjson_arr_size(defined)) return CB_PLAN_INVALID;
        for (size_t j=0;j<i;++j) if (!strcmp(request->labels[i],request->labels[j])) return CB_PLAN_INVALID;
    }
    yyjson_val *old_checklist=yyjson_obj_get(card,"checklist");
    size_t old_count=old_checklist?yyjson_arr_size(old_checklist):0;
    int checklist_same=!request->checklist_present || request->checklist_count==old_count;
    if (request->checklist_present) for (size_t i=0;i<request->checklist_count;++i) {
        const cb_checklist_update_item *item=&request->checklist[i];
        if (!cb_valid_text(item->text.data,item->text.length,512,0,0) || (item->completed!=0 && item->completed!=1)) return CB_PLAN_INVALID;
        if (item->id) {
            if (!valid_id(item->id) || !old_checklist || array_index(old_checklist,item->id)==old_count) return CB_PLAN_INVALID;
            for (size_t j=0;j<i;++j) if (request->checklist[j].id && !strcmp(item->id,request->checklist[j].id)) return CB_PLAN_INVALID;
        } else if (!random) return CB_PLAN_INVALID;
        if (checklist_same) {
            yyjson_val *old=yyjson_arr_get(old_checklist,i);
            if (!item->id || !yyjson_equals_str(yyjson_obj_get(old,"id"),item->id) ||
                !equal_slice(yyjson_obj_get(old,"text"),item->text) || yyjson_get_bool(yyjson_obj_get(old,"completed"))!=!!item->completed) checklist_same=0;
        }
    }
    int changed=(request->title && !equal_slice(yyjson_obj_get(card,"title"),*request->title)) ||
        (request->description && !equal_slice(yyjson_obj_get(card,"description"),*request->description)) ||
        (request->labels_present && !label_list_equal(yyjson_obj_get(card,"labels"),request->labels,request->label_count)) ||
        (request->assignee.present && !optional_equal(yyjson_obj_get(card,"assignee"),request->assignee.value)) ||
        (request->priority.present && !optional_equal(yyjson_obj_get(card,"priority"),request->priority.value)) ||
        (request->due_date.present && !optional_equal(yyjson_obj_get(card,"due_date"),request->due_date.value)) || !checklist_same;
    if (!changed) return make_noop(store,card_id,out);
    if (*actual==CB_POSITION_MAX) return CB_PLAN_EXHAUSTED;
    char now[21]; if (!read_clock(clock,clock_ctx,now)) return CB_PLAN_IO;
    builder b={0}; if (!builder_init(&b)) return CB_PLAN_NO_MEMORY;
    char stamp[31]; if (!later_timestamp(now,card,stamp)) { builder_free(&b); return CB_PLAN_EXHAUSTED; }
    yyjson_mut_val *image=yyjson_val_mut_copy(b.doc,card); cb_slice time={stamp,30};
    int ok=image && (!request->title || put_slice(b.doc,image,"title",*request->title)) &&
        (!request->description || put_slice(b.doc,image,"description",*request->description)) &&
        (!request->assignee.present || set_optional(b.doc,image,"assignee",request->assignee.value)) &&
        (!request->priority.present || set_optional(b.doc,image,"priority",request->priority.value)) &&
        (!request->due_date.present || set_optional(b.doc,image,"due_date",request->due_date.value)) &&
        put_uint(b.doc,image,"revision",*actual+1) && put_slice(b.doc,image,"updated_at",time);
    if (ok && request->labels_present) {
        yyjson_mut_val *arr=yyjson_mut_arr(b.doc),*key=yyjson_mut_strcpy(b.doc,"labels"); ok=arr && key;
        for (size_t i=0;i<request->label_count && ok;++i) {
            yyjson_mut_val *v=yyjson_mut_strcpy(b.doc,request->labels[i]); ok=v && yyjson_mut_arr_append(arr,v);
        }
        if (ok) ok=yyjson_mut_obj_put(image,key,arr);
    }
    if (ok && request->checklist_present) {
        char generated[128][33]; size_t generated_count=0;
        yyjson_mut_val *arr=yyjson_mut_arr(b.doc),*key=yyjson_mut_strcpy(b.doc,"checklist"); ok=arr && key;
        for (size_t i=0;i<request->checklist_count && ok;++i) {
            const cb_checklist_update_item *item=&request->checklist[i]; const char *id=item->id;
            if (!id) {
                s=make_id(store,random,random_ctx,(const char (*)[33])generated,generated_count,generated[generated_count]);
                if (s!=CB_PLAN_OK) { builder_free(&b); return s; }
                id=generated[generated_count++];
            }
            yyjson_mut_val *v=yyjson_mut_obj(b.doc);
            ok=v && yyjson_mut_obj_add_strcpy(b.doc,v,"id",id) && put_slice(b.doc,v,"text",item->text) &&
               yyjson_mut_obj_add_bool(b.doc,v,"completed",!!item->completed) && yyjson_mut_arr_append(arr,v);
        }
        if (ok) ok=yyjson_mut_obj_put(image,key,arr);
    }
    if (!ok || !add_change(&b,1,0,board_id,card_id,image)) { builder_free(&b); return CB_PLAN_NO_MEMORY; }
    return finish(store,&b,card_id,out);
}
static cb_plan_status cb_domain_plan_card_delete(const cb_domain_view *store,const char *card_id,cb_expected_revision expected,
    cb_domain_plan **out,uint64_t *actual)
{
    yyjson_val *card; cb_plan_status s=card_target(store,card_id,expected,out,actual,&card);
    if (s!=CB_PLAN_OK) return s;
    const char *board=yyjson_get_str(yyjson_obj_get(card,"board_id"));
    builder b={0}; if (!builder_init(&b)) return CB_PLAN_NO_MEMORY;
    if (!add_change(&b,1,1,board,card_id,NULL)) { builder_free(&b); return CB_PLAN_NO_MEMORY; }
    return finish(store,&b,card_id,out);
}

static cb_plan_status cb_domain_plan_card_move(const cb_domain_view *store,const char *card_id,cb_expected_revision expected,
    const char *destination,cb_position_anchor anchor,cb_domain_clock_fn clock,void *clock_ctx,
    cb_domain_plan **out,uint64_t *actual)
{
    yyjson_val *card; cb_plan_status status=card_target(store,card_id,expected,out,actual,&card);
    if (status!=CB_PLAN_OK) return status;
    if (!valid_id(destination) || (anchor.before && anchor.after)) return CB_PLAN_INVALID;
    const char *board_id=yyjson_get_str(yyjson_obj_get(card,"board_id"));
    const char *source=yyjson_get_str(yyjson_obj_get(card,"column_id"));
    yyjson_val *board=find_board(store,board_id); if (!board) return CB_PLAN_INVALID;
    yyjson_val *columns=yyjson_obj_get(board,"columns"); size_t column_index=array_index(columns,destination);
    if (column_index==yyjson_arr_size(columns)) return CB_PLAN_NOT_FOUND;
    int same=!strcmp(source,destination);
    yyjson_val *limit=yyjson_obj_get(yyjson_arr_get(columns,column_index),"wip_limit");
    if (!same && limit && !yyjson_is_null(limit) && cards_in_column(store,board_id,destination)>=yyjson_get_uint(limit)) return CB_PLAN_WIP_LIMIT;
    ordered_card *cards=NULL; size_t count=0;
    status=ordered_cards(store,board_id,destination,card_id,&cards,&count); if (status!=CB_PLAN_OK) return status;
    size_t index=count; const char *anchor_id=anchor.before?anchor.before:anchor.after;
    if (anchor_id) {
        if (!valid_id(anchor_id) || !strcmp(anchor_id,card_id)) { free(cards); return CB_PLAN_INVALID; }
        index=0; while (index<count && strcmp(cards[index].id,anchor_id)) ++index;
        if (index==count) { free(cards); return CB_PLAN_NOT_FOUND; }
        if (anchor.after) ++index;
    }
    if (same) {
        uint64_t old_position=yyjson_get_uint(yyjson_obj_get(card,"position")); size_t old_index=0;
        while (old_index<count && cards[old_index].position<old_position) ++old_index;
        if (old_index==index) { free(cards); return make_noop(store,card_id,out); }
    }
    if (*actual==CB_POSITION_MAX) { free(cards); return CB_PLAN_EXHAUSTED; }
    uint64_t position=0,previous=index?cards[index-1].position:0,next=index<count?cards[index].position:0;
    cb_order_status order=cb_position_between(previous,index<count,next,&position);
    if (order==CB_ORDER_INVALID) { free(cards); return CB_PLAN_INVALID; }
    int rebalance=order==CB_ORDER_REBALANCE;
    if (rebalance && count>=CB_POSITION_MAX/CB_POSITION_GAP) { free(cards); return CB_PLAN_EXHAUSTED; }
    if (rebalance) position=((uint64_t)index+1)*CB_POSITION_GAP;
    char now[21]; if (!read_clock(clock,clock_ctx,now)) { free(cards); return CB_PLAN_IO; }
    builder b={0}; if (!builder_init(&b)) { free(cards); return CB_PLAN_NO_MEMORY; }
    if (rebalance) for (size_t i=0;i<count;++i) {
        uint64_t next_position=((uint64_t)i+1+(i>=index))*CB_POSITION_GAP;
        if (cards[i].position==next_position) continue;
        int ok=add_position_change(&b,board_id,cards[i].image,next_position,now);
        if (ok<=0) { free(cards); builder_free(&b); return ok<0?CB_PLAN_EXHAUSTED:CB_PLAN_NO_MEMORY; }
    }
    free(cards);
    char stamp[31]; if (!later_timestamp(now,card,stamp)) { builder_free(&b); return CB_PLAN_EXHAUSTED; }
    yyjson_mut_val *image=yyjson_val_mut_copy(b.doc,card); cb_slice time={stamp,30},dest={destination,32};
    int ok=image && put_slice(b.doc,image,"column_id",dest) && put_uint(b.doc,image,"position",position) &&
        put_uint(b.doc,image,"revision",*actual+1) && put_slice(b.doc,image,"updated_at",time);
    if (!ok || !add_change(&b,1,0,board_id,card_id,image)) { builder_free(&b); return CB_PLAN_NO_MEMORY; }
    return finish(store,&b,card_id,out);
}

static cb_plan_status cb_domain_plan_column_delete(const cb_domain_view *store,const char *board_id,const char *column_id,
    cb_expected_revision expected,const char *destination,cb_domain_clock_fn clock,void *clock_ctx,
    cb_domain_plan **out,uint64_t *actual)
{
    yyjson_val *board; cb_plan_status status=board_target(store,board_id,expected,out,actual,&board);
    if (status!=CB_PLAN_OK) return status;
    if (!valid_id(column_id) || (destination && (!valid_id(destination) || !strcmp(destination,column_id)))) return CB_PLAN_INVALID;
    yyjson_val *columns=yyjson_obj_get(board,"columns"); size_t source_index=array_index(columns,column_id);
    if (source_index==yyjson_arr_size(columns)) return CB_PLAN_NOT_FOUND;
    if (yyjson_arr_size(columns)==1) return CB_PLAN_INVALID;
    size_t destination_index=0;
    if (destination) {
        destination_index=array_index(columns,destination);
        if (destination_index==yyjson_arr_size(columns)) return CB_PLAN_NOT_FOUND;
    }
    ordered_card *source=NULL,*target=NULL; size_t source_count=0,target_count=0;
    status=ordered_cards(store,board_id,column_id,NULL,&source,&source_count);
    if (status!=CB_PLAN_OK) return status;
    if (source_count && !destination) { free(source); return CB_PLAN_INVALID; }
    if (destination) {
        status=ordered_cards(store,board_id,destination,NULL,&target,&target_count);
        if (status!=CB_PLAN_OK) { free(source); return status; }
        if (source_count>SIZE_MAX-target_count) { free(source); free(target); return CB_PLAN_EXHAUSTED; }
        yyjson_val *limit=yyjson_obj_get(yyjson_arr_get(columns,destination_index),"wip_limit");
        if (limit && !yyjson_is_null(limit) && source_count+target_count>yyjson_get_uint(limit)) {
            free(source); free(target); return CB_PLAN_WIP_LIMIT;
        }
    }
    if (*actual==CB_POSITION_MAX) { free(source); free(target); return CB_PLAN_EXHAUSTED; }
    char now[21]={0};
    if (source_count && !read_clock(clock,clock_ctx,now)) { free(source); free(target); return CB_PLAN_IO; }
    uint64_t previous=target_count?target[target_count-1].position:0;
    int rebalance=source_count>(CB_POSITION_MAX-previous)/CB_POSITION_GAP;
    if (rebalance && source_count+target_count>CB_POSITION_MAX/CB_POSITION_GAP) {
        free(source); free(target); return CB_PLAN_EXHAUSTED;
    }
    builder b={0}; if (!builder_init(&b)) { free(source); free(target); return CB_PLAN_NO_MEMORY; }
    if (rebalance) for (size_t i=0;i<target_count;++i) {
        uint64_t position=((uint64_t)i+1)*CB_POSITION_GAP;
        if (target[i].position==position) continue;
        int ok=add_position_change(&b,board_id,target[i].image,position,now);
        if (ok<=0) { free(source); free(target); builder_free(&b); return ok<0?CB_PLAN_EXHAUSTED:CB_PLAN_NO_MEMORY; }
    }
    for (size_t i=0;i<source_count;++i) {
        uint64_t revision=yyjson_get_uint(yyjson_obj_get(source[i].image,"revision"));
        if (revision==CB_POSITION_MAX) { free(source); free(target); builder_free(&b); return CB_PLAN_EXHAUSTED; }
        uint64_t position=rebalance?((uint64_t)target_count+i+1)*CB_POSITION_GAP:previous+((uint64_t)i+1)*CB_POSITION_GAP;
        char stamp[31];
        if (!later_timestamp(now,source[i].image,stamp)) { free(source); free(target); builder_free(&b); return CB_PLAN_EXHAUSTED; }
        yyjson_mut_val *image=yyjson_val_mut_copy(b.doc,source[i].image); cb_slice time={stamp,30},dest={destination,32};
        int ok=image && put_slice(b.doc,image,"column_id",dest) && put_uint(b.doc,image,"position",position) &&
            put_uint(b.doc,image,"revision",revision+1) && put_slice(b.doc,image,"updated_at",time);
        if (!ok || !add_change(&b,1,0,board_id,source[i].id,image)) {
            free(source); free(target); builder_free(&b); return CB_PLAN_NO_MEMORY;
        }
    }
    free(source); free(target);
    yyjson_mut_val *image=yyjson_val_mut_copy(b.doc,board),*arr=image?yyjson_mut_obj_get(image,"columns"):NULL;
    int ok=arr && yyjson_mut_arr_remove(arr,source_index) && put_uint(b.doc,image,"revision",*actual+1);
    if (!ok || !add_change(&b,0,0,board_id,NULL,image)) { builder_free(&b); return CB_PLAN_NO_MEMORY; }
    return finish(store,&b,column_id,out);
}

static yyjson_doc *read_config(const cb_slice *config,cb_plan_status *status)
{
    *status=CB_PLAN_INVALID;
    if (!config || !config->data || config->length>(64u * 1024u * 1024u)) return NULL;
    yyjson_read_err error;
    yyjson_doc *doc=yyjson_read_opts((char *)(void *)config->data,config->length,0,NULL,&error);
    if (!doc && error.code==YYJSON_READ_ERROR_MEMORY_ALLOCATION) *status=CB_PLAN_NO_MEMORY;
    if (doc && !cb_entity_valid_config(yyjson_doc_get_root(doc))) { yyjson_doc_free(doc); return NULL; }
    return doc;
}
static cb_plan_status cb_domain_plan_board_create_with_config(const cb_domain_view *store,cb_domain_random_fn random,void *ctx,
    cb_slice prefix,cb_slice name,cb_slice description,const cb_slice *config,cb_domain_plan **out)
{
    if (out) *out=NULL;
    if (!config) return cb_domain_plan_board_create(store,random,ctx,prefix,name,description,out);
    if (!out) return CB_PLAN_INVALID;
    cb_plan_status parsed; yyjson_doc *settings=read_config(config,&parsed); if (!settings) return parsed;
    cb_domain_plan *initial=NULL; cb_plan_status status=cb_domain_plan_board_create(store,random,ctx,prefix,name,description,&initial);
    if (status!=CB_PLAN_OK) { yyjson_doc_free(settings); return status; }
    yyjson_mut_val *image=initial->change_count==1?initial->changes[0].image:NULL;
    yyjson_mut_val *key=yyjson_mut_strcpy(initial->images,"config");
    yyjson_mut_val *value=yyjson_val_mut_copy(initial->images,yyjson_doc_get_root(settings));
    yyjson_doc_free(settings);
    if (!image || !key || !value || !yyjson_mut_obj_put(image,key,value)) {
        cb_domain_plan_destroy(initial); return CB_PLAN_NO_MEMORY;
    }
    *out=initial; return CB_PLAN_OK;
}
static cb_plan_status cb_domain_plan_board_update_with_config(const cb_domain_view *store,const char *id,cb_expected_revision expected,
    const cb_slice *name,const cb_slice *description,cb_optional_text_update config,cb_domain_plan **out,uint64_t *actual)
{
    if (!config.present) return cb_domain_plan_board_update(store,id,expected,name,description,out,actual);
    yyjson_val *board; cb_plan_status status=board_target(store,id,expected,out,actual,&board);
    if (status!=CB_PLAN_OK) return status;
    if (config.present!=1 || (name && !cb_valid_text(name->data,name->length,512,0,0)) ||
        (description && !cb_valid_text(description->data,description->length,256u*1024u,1,1))) return CB_PLAN_INVALID;
    cb_plan_status parsed=CB_PLAN_INVALID; yyjson_doc *settings=config.value?read_config(config.value,&parsed):NULL;
    if (config.value && !settings) return parsed;
    yyjson_val *old=yyjson_obj_get(board,"config"),*value=settings?yyjson_doc_get_root(settings):NULL;
    int same=value ? (old && yyjson_equals(old,value)) : (!old || yyjson_is_null(old));
    int changed=!same || (name && !equal_slice(yyjson_obj_get(board,"name"),*name)) ||
        (description && !equal_slice(yyjson_obj_get(board,"description"),*description));
    if (!changed) { yyjson_doc_free(settings); return make_noop(store,id,out); }
    if (*actual==CB_POSITION_MAX) { yyjson_doc_free(settings); return CB_PLAN_EXHAUSTED; }
    builder b={0}; if (!builder_init(&b)) { yyjson_doc_free(settings); return CB_PLAN_NO_MEMORY; }
    yyjson_mut_val *image=yyjson_val_mut_copy(b.doc,board),*key=yyjson_mut_strcpy(b.doc,"config"),
        *v=value?yyjson_val_mut_copy(b.doc,value):yyjson_mut_null(b.doc);
    int ok=image && key && v && yyjson_mut_obj_put(image,key,v) &&
        (!name || put_slice(b.doc,image,"name",*name)) &&
        (!description || put_slice(b.doc,image,"description",*description)) && put_uint(b.doc,image,"revision",*actual+1);
    yyjson_doc_free(settings);
    if (!ok || !add_change(&b,0,0,id,NULL,image)) { builder_free(&b); return CB_PLAN_NO_MEMORY; }
    return finish(store,&b,id,out);
}

typedef struct supplied_values {
    const cb_domain_inputs *input;
    size_t next_id;
    cb_domain_needed needed;
} supplied_values;
static int supplied_id(void *ctx,char out[33])
{
    supplied_values *v=ctx;
    if (!v->input->ids || v->next_id>=v->input->id_count) {
        v->needed=CB_DOMAIN_ID; return 1;
    }
    memcpy(out,v->input->ids+33*v->next_id,33); ++v->next_id; return 0;
}
static int supplied_time(void *ctx,char out[21])
{
    supplied_values *v=ctx;
    if (!v->input->has_timestamp) { v->needed=CB_DOMAIN_TIME; return 1; }
    memcpy(out,v->input->timestamp,21); return 0;
}
cb_plan_status cb_domain_plan_command(const cb_domain_view *v,const cb_command *command,
    const cb_domain_inputs *input,cb_domain_needed *needed,cb_domain_plan **out,uint64_t *actual)
{
    if (out) *out=NULL;
    if (actual) *actual=0;
    if (needed) *needed=CB_DOMAIN_NOTHING;
    if (!v || !v->board_count || !v->card_count || !v->board_at || !v->card_at ||
        !command || !input || !needed || !out || !actual || input->id_count>SIZE_MAX/33 ||
        input->current_sequence>CB_POSITION_MAX) return CB_PLAN_INVALID;
    supplied_values values={input,0,CB_DOMAIN_NOTHING}; cb_plan_status s;
    switch (command->kind) {
    case CB_BOARD_CREATE: s=cb_domain_plan_board_create_with_config(v,supplied_id,&values,command->as.board_create.prefix,command->as.board_create.name,command->as.board_create.description,command->as.board_create.config_json,out); break;
    case CB_BOARD_UPDATE: s=cb_domain_plan_board_update_with_config(v,command->board_id,command->expected,command->as.board_update.name,command->as.board_update.description,command->as.board_update.config_json,out,actual); break;
    case CB_BOARD_DELETE: s=cb_domain_plan_board_delete(v,command->board_id,command->expected,out,actual); break;
    case CB_COLUMN_ADD: s=cb_domain_plan_column_add(v,supplied_id,&values,command->board_id,command->expected,command->as.column_add.name,command->as.column_add.wip_limit,command->as.column_add.anchor,out,actual); break;
    case CB_COLUMN_UPDATE: s=cb_domain_plan_column_update(v,command->board_id,command->entity_id,command->expected,command->as.column_update.name,command->as.column_update.limit,out,actual); break;
    case CB_COLUMN_MOVE: s=cb_domain_plan_column_move(v,command->board_id,command->entity_id,command->expected,command->as.column_move.anchor,out,actual); break;
    case CB_COLUMN_DELETE: s=cb_domain_plan_column_delete(v,command->board_id,command->entity_id,command->expected,command->as.column_delete.destination,supplied_time,&values,out,actual); break;
    case CB_LABEL_ADD: s=cb_domain_plan_label_add(v,supplied_id,&values,command->board_id,command->expected,command->as.label.name,out,actual); break;
    case CB_LABEL_UPDATE: s=cb_domain_plan_label_update(v,command->board_id,command->entity_id,command->expected,command->as.label.name,out,actual); break;
    case CB_LABEL_DELETE: s=cb_domain_plan_label_delete(v,command->board_id,command->entity_id,command->expected,supplied_time,&values,out,actual); break;
    case CB_CARD_CREATE: s=cb_domain_plan_card_create(v,supplied_id,&values,supplied_time,&values,command->board_id,&command->as.card_create,out); break;
    case CB_CARD_UPDATE: s=cb_domain_plan_card_update(v,command->entity_id,command->expected,&command->as.card_update,supplied_id,&values,supplied_time,&values,out,actual); break;
    case CB_CARD_MOVE: s=cb_domain_plan_card_move(v,command->entity_id,command->expected,command->as.card_move.destination,command->as.card_move.anchor,supplied_time,&values,out,actual); break;
    case CB_CARD_DELETE: s=cb_domain_plan_card_delete(v,command->entity_id,command->expected,out,actual); break;
    default: s=CB_PLAN_INVALID; break;
    }
    *needed=values.needed;
    if (s==CB_PLAN_IO && values.needed!=CB_DOMAIN_NOTHING) return CB_PLAN_INPUT_REQUIRED;
    if (s==CB_PLAN_OK) {
        if (!(*out)->no_op && input->current_sequence==CB_POSITION_MAX) {
            cb_domain_plan_destroy(*out); *out=NULL; return CB_PLAN_EXHAUSTED;
        }
        (*out)->sequence=input->current_sequence+((*out)->no_op?0:1);
    }
    return s;
}
