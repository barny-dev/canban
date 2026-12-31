#include "state_validation.h"
#include "entity.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct board_info {
    yyjson_val *image;
    const char *id;
    char prefix[13];
    size_t counts[64];
} board_info;
typedef struct card_info {
    const char *id,*board,*column;
    uint64_t number,position;
} card_info;
static int board_id_cmp(const void *a,const void *b)
{ const board_info *x=a,*y=b; return strcmp(x->id,y->id); }
static int prefix_cmp(const void *a,const void *b)
{ const board_info *x=a,*y=b; return strcmp(x->prefix,y->prefix); }
static int card_id_cmp(const void *a,const void *b)
{ const card_info *x=a,*y=b; return strcmp(x->id,y->id); }
static int card_number_cmp(const void *a,const void *b)
{
    const card_info *x=a,*y=b; int c=strcmp(x->board,y->board);
    if (c) return c;
    return (x->number>y->number)-(x->number<y->number);
}
static int card_position_cmp(const void *a,const void *b)
{
    const card_info *x=a,*y=b; int c=strcmp(x->board,y->board);
    if (c) return c;
    c=strcmp(x->column,y->column);
    if (c) return c;
    return (x->position>y->position)-(x->position<y->position);
}
static board_info *find_board(board_info *boards,size_t n,const char *id)
{
    size_t lo=0,hi=n;
    while (lo<hi) { size_t mid=lo+(hi-lo)/2; int c=strcmp(boards[mid].id,id); if (c<0) lo=mid+1; else hi=mid; }
    return lo<n && !strcmp(boards[lo].id,id) ? &boards[lo] : NULL;
}
static int string_pointer_cmp(const void *a,const void *b)
{ return strcmp(*(const char *const *)a,*(const char *const *)b); }
static cb_state_status unique_entity_ids(yyjson_val *const *boards,size_t bn,yyjson_val *const *cards,size_t cn)
{
    size_t count=0;
    if (bn>SIZE_MAX-cn) return CB_STATE_NO_MEMORY;
    count=bn+cn;
    for (size_t i=0;i<bn;++i) {
        size_t columns=yyjson_arr_size(yyjson_obj_get(boards[i],"columns"));
        size_t labels=yyjson_arr_size(yyjson_obj_get(boards[i],"labels"));
        if (columns>SIZE_MAX-count || labels>SIZE_MAX-count-columns) return CB_STATE_NO_MEMORY;
        count+=columns+labels;
    }
    for (size_t i=0;i<cn;++i) {
        yyjson_val *items=yyjson_obj_get(cards[i],"checklist"); size_t n=items?yyjson_arr_size(items):0;
        if (n>SIZE_MAX-count) return CB_STATE_NO_MEMORY;
        count+=n;
    }
    if (count>SIZE_MAX/sizeof(char *)) return CB_STATE_NO_MEMORY;
    const char **ids=count?malloc(count*sizeof(*ids)):NULL;
    if (count && !ids) return CB_STATE_NO_MEMORY;
    size_t at=0;
    for (size_t i=0;i<bn;++i) {
        ids[at++]=yyjson_get_str(yyjson_obj_get(boards[i],"id"));
        const char *names[]={"columns","labels"};
        for (size_t k=0;k<2;++k) {
            yyjson_val *array=yyjson_obj_get(boards[i],names[k]),*item; size_t j,n;
            yyjson_arr_foreach(array,j,n,item) ids[at++]=yyjson_get_str(yyjson_obj_get(item,"id"));
        }
    }
    for (size_t i=0;i<cn;++i) {
        ids[at++]=yyjson_get_str(yyjson_obj_get(cards[i],"id"));
        yyjson_val *items=yyjson_obj_get(cards[i],"checklist"),*item; size_t j,n;
        if (items) yyjson_arr_foreach(items,j,n,item) ids[at++]=yyjson_get_str(yyjson_obj_get(item,"id"));
    }
    if (count) qsort(ids,count,sizeof(*ids),string_pointer_cmp);
    cb_state_status status=CB_STATE_VALID;
    for (size_t i=1;i<count;++i) if (!strcmp(ids[i-1],ids[i])) { status=CB_STATE_INVALID; break; }
    free(ids); return status;
}
cb_state_status cb_state_validate(yyjson_val *const *boards,size_t bn,
                                  yyjson_val *const *cards,size_t cn)
{
    if ((!boards && bn) || (!cards && cn) || bn>SIZE_MAX/sizeof(board_info) || cn>SIZE_MAX/sizeof(card_info)) return CB_STATE_INVALID;
    board_info *b=bn?calloc(bn,sizeof(*b)):NULL;
    board_info *prefix=bn?malloc(bn*sizeof(*prefix)):NULL;
    card_info *c=cn?calloc(cn,sizeof(*c)):NULL;
    if ((bn && (!b || !prefix)) || (cn && !c)) { free(b); free(prefix); free(c); return CB_STATE_NO_MEMORY; }
    cb_state_status status=CB_STATE_INVALID;
    for (size_t i=0;i<bn;++i) {
        yyjson_val *id=yyjson_obj_get(boards[i],"id"), *p=yyjson_obj_get(boards[i],"prefix");
        if (!yyjson_is_str(id) || !cb_entity_valid_board(boards[i],yyjson_get_str(id))) goto done;
        b[i].image=boards[i]; b[i].id=yyjson_get_str(id);
        size_t n=yyjson_get_len(p); const char *s=yyjson_get_str(p);
        for (size_t j=0;j<n;++j) b[i].prefix[j]=(char)(s[j]>='A'&&s[j]<='Z'?s[j]-'A'+'a':s[j]);
    }
    if (bn) { memcpy(prefix,b,bn*sizeof(*b)); qsort(prefix,bn,sizeof(*prefix),prefix_cmp); qsort(b,bn,sizeof(*b),board_id_cmp); }
    for (size_t i=1;i<bn;++i) if (!strcmp(prefix[i-1].prefix,prefix[i].prefix) || !strcmp(b[i-1].id,b[i].id)) goto done;
    for (size_t i=0;i<cn;++i) {
        yyjson_val *id=yyjson_obj_get(cards[i],"id"), *board=yyjson_obj_get(cards[i],"board_id");
        if (!yyjson_is_str(id) || !yyjson_is_str(board) ||
            !cb_entity_valid_card(cards[i],yyjson_get_str(board),yyjson_get_str(id))) goto done;
        c[i].id=yyjson_get_str(id); c[i].board=yyjson_get_str(board);
        c[i].column=yyjson_get_str(yyjson_obj_get(cards[i],"column_id"));
        c[i].number=yyjson_get_uint(yyjson_obj_get(cards[i],"number"));
        c[i].position=yyjson_get_uint(yyjson_obj_get(cards[i],"position"));
        board_info *owner=find_board(b,bn,c[i].board); if (!owner || find_board(b,bn,c[i].id)) goto done;
        if (c[i].number>=yyjson_get_uint(yyjson_obj_get(owner->image,"next_card_number"))) goto done;
        yyjson_val *columns=yyjson_obj_get(owner->image,"columns"), *column; size_t index,total; int found=0;
        yyjson_arr_foreach(columns,index,total,column) {
            if (!strcmp(yyjson_get_str(yyjson_obj_get(column,"id")),c[i].column)) {
                ++owner->counts[index]; yyjson_val *limit=yyjson_obj_get(column,"wip_limit");
                if (limit && !yyjson_is_null(limit) && owner->counts[index]>yyjson_get_uint(limit)) goto done;
                found=1; break;
            }
        }
        if (!found) goto done;
        yyjson_val *labels=yyjson_obj_get(cards[i],"labels"), *label_defs=yyjson_obj_get(owner->image,"labels"), *label;
        size_t li,ln; yyjson_arr_foreach(labels,li,ln,label) {
            int exists=0; size_t di,dn; yyjson_val *definition;
            yyjson_arr_foreach(label_defs,di,dn,definition)
                if (!strcmp(yyjson_get_str(label),yyjson_get_str(yyjson_obj_get(definition,"id")))) { exists=1; break; }
            if (!exists) goto done;
        }
    }
    if (cn) qsort(c,cn,sizeof(*c),card_id_cmp);
    for (size_t i=1;i<cn;++i) if (!card_id_cmp(&c[i-1],&c[i])) goto done;
    if (cn) qsort(c,cn,sizeof(*c),card_number_cmp);
    for (size_t i=1;i<cn;++i) if (!card_number_cmp(&c[i-1],&c[i])) goto done;
    if (cn) qsort(c,cn,sizeof(*c),card_position_cmp);
    for (size_t i=1;i<cn;++i) if (!card_position_cmp(&c[i-1],&c[i])) goto done;
    status=unique_entity_ids(boards,bn,cards,cn);
done:
    free(b); free(prefix); free(c); return status;
}
