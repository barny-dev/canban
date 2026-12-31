#include "change_codec.h"
#include "validation.h"
#include "entity.h"
#include <stdlib.h>
#include <string.h>

static int name_is(yyjson_val *key,const char *s)
{ size_t n=strlen(s); return yyjson_get_len(key)==n && !memcmp(yyjson_get_str(key),s,n); }
static int str_is(yyjson_val *v,const char *s)
{ size_t n=strlen(s); return yyjson_is_str(v) && yyjson_get_len(v)==n && !memcmp(yyjson_get_str(v),s,n); }
static int key_cmp(const void *a,const void *b)
{
    const cb_change *x=a,*y=b;
    if (x->is_card!=y->is_card) return x->is_card-y->is_card;
    int board=strcmp(x->board_id,y->board_id);
    return board || !x->is_card ? board : strcmp(x->card_id,y->card_id);
}
static int parse_change(yyjson_val *v,cb_change *out)
{
    if (!yyjson_is_obj(v)) return 0;
    yyjson_obj_iter it=yyjson_obj_iter_with(v); yyjson_val *key;
    unsigned seen=0; int kind=-1,action=-1;
    memset(out,0,sizeof(*out));
    while ((key=yyjson_obj_iter_next(&it))) {
        yyjson_val *value=yyjson_obj_iter_get_val(key); unsigned bit;
        if (name_is(key,"type")) {
            bit=1; kind=str_is(value,"board")?0:str_is(value,"card")?1:-1; if (kind<0) return 0;
        } else if (name_is(key,"action")) {
            bit=2; action=str_is(value,"put")?0:str_is(value,"delete")?1:-1; if (action<0) return 0;
        } else if (name_is(key,"board_id")) {
            bit=4; if (!yyjson_is_str(value) || !cb_valid_id(yyjson_get_str(value),yyjson_get_len(value))) return 0;
            memcpy(out->board_id,yyjson_get_str(value),32);
        } else if (name_is(key,"card_id")) {
            bit=8; if (!yyjson_is_str(value) || !cb_valid_id(yyjson_get_str(value),yyjson_get_len(value))) return 0;
            memcpy(out->card_id,yyjson_get_str(value),32);
        } else if (name_is(key,"image")) {
            bit=16; if (!yyjson_is_obj(value)) return 0; out->image=value;
        } else return 0;
        if (seen & bit) return 0;
        seen|=bit;
    }
    if ((seen&7)!=7 || (kind==1)!=!!(seen&8) || (action==0)!=!!(seen&16)) return 0;
    out->is_card=kind; out->is_delete=action; return 1;
}
cb_change_status cb_changes_visit(const char *json,size_t size,cb_change_visitor visitor,void *ctx)
{
    if (!json || !visitor) return CB_CHANGE_INVALID;
    yyjson_read_err error;
    yyjson_doc *doc=yyjson_read_opts((char *)(void *)json,size,0,NULL,&error);
    if (!doc) return error.code==YYJSON_READ_ERROR_MEMORY_ALLOCATION?CB_CHANGE_NO_MEMORY:CB_CHANGE_INVALID;
    yyjson_val *root=yyjson_doc_get_root(doc), *array=NULL; cb_change *changes=NULL, *sorted=NULL;
    cb_change_status result=CB_CHANGE_INVALID;
    if (!yyjson_is_obj(root) || yyjson_obj_size(root)!=1) goto done;
    yyjson_obj_iter iter=yyjson_obj_iter_with(root); yyjson_val *key=yyjson_obj_iter_next(&iter);
    if (!key || !name_is(key,"changes")) goto done;
    array=yyjson_obj_iter_get_val(key); if (!yyjson_is_arr(array)) goto done;
    size_t count=yyjson_arr_size(array);
    if (!count || count > SIZE_MAX/sizeof(*changes)) goto done;
    changes=calloc(count,sizeof(*changes));
    if (!changes) { result=CB_CHANGE_NO_MEMORY; goto done; }
    yyjson_arr_iter a=yyjson_arr_iter_with(array); yyjson_val *value; size_t i=0;
    while ((value=yyjson_arr_iter_next(&a))) if (!parse_change(value,&changes[i++])) goto done;
    sorted=malloc(count*sizeof(*sorted));
    if (!sorted) { result=CB_CHANGE_NO_MEMORY; goto done; }
    memcpy(sorted,changes,count*sizeof(*sorted));
    qsort(sorted,count,sizeof(*sorted),key_cmp);
    for (i=1;i<count;++i) if (!key_cmp(&sorted[i-1],&sorted[i])) goto done;
    for (i=0;i<count;++i) {
        result=visitor(ctx,&changes[i]); if (result!=CB_CHANGE_OK) goto done;
    }
    result=CB_CHANGE_OK;
done:
    free(sorted); free(changes); yyjson_doc_free(doc); return result;
}

cb_change_status cb_change_validate_image(void *ctx,const cb_change *change)
{
    (void)ctx;
    if (!change) return CB_CHANGE_INVALID;
    if (change->is_delete) return CB_CHANGE_OK;
    int valid=change->is_card ? cb_entity_valid_card(change->image,change->board_id,change->card_id)
                              : cb_entity_valid_board(change->image,change->board_id);
    return valid ? CB_CHANGE_OK : CB_CHANGE_INVALID;
}
