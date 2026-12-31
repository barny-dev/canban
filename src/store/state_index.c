#include "state_index.h"
#include "validation.h"
#include <stdlib.h>
#include <string.h>

typedef struct board_key { const char *id; char prefix[13]; size_t index; } board_key;
typedef struct card_key { const char *id,*board; char prefix[13]; uint64_t number,position; size_t column,index; } card_key;
struct cb_state_index { board_key *board_id,*prefix; card_key *card_id,*reference,*order; size_t boards,cards; };
static int board_id_cmp(const void *a,const void *b) { return strcmp(((const board_key *)a)->id,((const board_key *)b)->id); }
static int prefix_cmp(const void *a,const void *b) { return strcmp(((const board_key *)a)->prefix,((const board_key *)b)->prefix); }
static int card_id_cmp(const void *a,const void *b) { return strcmp(((const card_key *)a)->id,((const card_key *)b)->id); }
static int ref_cmp(const void *a,const void *b)
{
    const card_key *x=a,*y=b; int n=strcmp(x->prefix,y->prefix); if (n) return n;
    return (x->number>y->number)-(x->number<y->number);
}
static int order_cmp(const void *a,const void *b)
{
    const card_key *x=a,*y=b; int n=strcmp(x->board,y->board); if (n) return n;
    if (x->column!=y->column) return (x->column>y->column)-(x->column<y->column);
    if (x->position!=y->position) return (x->position>y->position)-(x->position<y->position);
    return strcmp(x->id,y->id);
}
static void folded(char out[13],const char *input)
{
    size_t i=0; for (;input[i] && i<12;++i) out[i]=(char)(input[i]>='A'&&input[i]<='Z'?input[i]-'A'+'a':input[i]); out[i]=0;
}
void cb_state_index_free(cb_state_index *i)
{ if (i) { free(i->board_id); free(i->prefix); free(i->card_id); free(i->reference); free(i->order); free(i); } }
cb_state_index *cb_state_index_build(const cb_state *s)
{
    if (!s) return NULL;
    cb_state_index *ix=calloc(1,sizeof(*ix)); if (!ix) return NULL;
    ix->boards=cb_state_board_count(s); ix->cards=cb_state_card_count(s);
    if (ix->boards>SIZE_MAX/sizeof(board_key) || ix->cards>SIZE_MAX/sizeof(card_key)) goto fail;
    if (ix->boards) { ix->board_id=calloc(ix->boards,sizeof(board_key)); ix->prefix=calloc(ix->boards,sizeof(board_key)); }
    if (ix->cards) { ix->card_id=calloc(ix->cards,sizeof(card_key)); ix->reference=calloc(ix->cards,sizeof(card_key)); ix->order=calloc(ix->cards,sizeof(card_key)); }
    if ((ix->boards && (!ix->board_id || !ix->prefix)) || (ix->cards && (!ix->card_id || !ix->reference || !ix->order))) goto fail;
    for (size_t i=0;i<ix->boards;++i) {
        yyjson_val *board=cb_state_board_at(s,i); board_key *key=&ix->board_id[i];
        key->id=yyjson_get_str(yyjson_obj_get(board,"id")); key->index=i;
        folded(key->prefix,yyjson_get_str(yyjson_obj_get(board,"prefix"))); ix->prefix[i]=*key;
    }
    if (ix->boards) { qsort(ix->board_id,ix->boards,sizeof(board_key),board_id_cmp); qsort(ix->prefix,ix->boards,sizeof(board_key),prefix_cmp); }
    for (size_t i=0;i<ix->cards;++i) {
        yyjson_val *card=cb_state_card_at(s,i); card_key *key=&ix->card_id[i];
        key->id=yyjson_get_str(yyjson_obj_get(card,"id")); key->board=yyjson_get_str(yyjson_obj_get(card,"board_id")); key->index=i;
        key->number=yyjson_get_uint(yyjson_obj_get(card,"number")); key->position=yyjson_get_uint(yyjson_obj_get(card,"position"));
        size_t owner=cb_index_board_id(ix,key->board); if (owner==SIZE_MAX) goto fail;
        yyjson_val *board=cb_state_board_at(s,owner); folded(key->prefix,yyjson_get_str(yyjson_obj_get(board,"prefix")));
        const char *column=yyjson_get_str(yyjson_obj_get(card,"column_id")); yyjson_val *arr=yyjson_obj_get(board,"columns"),*v; size_t j,n;
        key->column=SIZE_MAX;
        yyjson_arr_foreach(arr,j,n,v) if (yyjson_equals_str(yyjson_obj_get(v,"id"),column)) { key->column=j; break; }
        if (key->column==SIZE_MAX) goto fail;
        ix->reference[i]=*key; ix->order[i]=*key;
    }
    if (ix->cards) { qsort(ix->card_id,ix->cards,sizeof(card_key),card_id_cmp); qsort(ix->reference,ix->cards,sizeof(card_key),ref_cmp); qsort(ix->order,ix->cards,sizeof(card_key),order_cmp); }
    return ix;
fail:
    cb_state_index_free(ix); return NULL;
}
size_t cb_index_board_id(const cb_state_index *ix,const char *id)
{
    if (!ix || !id) return SIZE_MAX;
    size_t lo=0,hi=ix->boards;
    while (lo<hi) { size_t mid=lo+(hi-lo)/2; int c=strcmp(ix->board_id[mid].id,id); if (c<0) lo=mid+1; else hi=mid; }
    return lo<ix->boards && !strcmp(ix->board_id[lo].id,id)?ix->board_id[lo].index:SIZE_MAX;
}
size_t cb_index_card_id(const cb_state_index *ix,const char *id)
{
    if (!ix || !id) return SIZE_MAX;
    size_t lo=0,hi=ix->cards;
    while (lo<hi) { size_t mid=lo+(hi-lo)/2; int c=strcmp(ix->card_id[mid].id,id); if (c<0) lo=mid+1; else hi=mid; }
    return lo<ix->cards && !strcmp(ix->card_id[lo].id,id)?ix->card_id[lo].index:SIZE_MAX;
}
size_t cb_index_board_prefix(const cb_state_index *ix,const char *prefix)
{
    if (!ix || !prefix || !cb_valid_prefix(prefix,strlen(prefix))) return SIZE_MAX;
    char key[13]; folded(key,prefix); size_t lo=0,hi=ix->boards;
    while (lo<hi) { size_t mid=lo+(hi-lo)/2; int c=strcmp(ix->prefix[mid].prefix,key); if (c<0) lo=mid+1; else hi=mid; }
    return lo<ix->boards && !strcmp(ix->prefix[lo].prefix,key)?ix->prefix[lo].index:SIZE_MAX;
}
size_t cb_index_card_reference(const cb_state_index *ix,const char *prefix,uint64_t number)
{
    if (!ix || !prefix || !cb_valid_prefix(prefix,strlen(prefix))) return SIZE_MAX;
    card_key key={0}; folded(key.prefix,prefix); key.number=number; size_t lo=0,hi=ix->cards;
    while (lo<hi) { size_t mid=lo+(hi-lo)/2; int c=ref_cmp(&ix->reference[mid],&key); if (c<0) lo=mid+1; else hi=mid; }
    return lo<ix->cards && !ref_cmp(&ix->reference[lo],&key)?ix->reference[lo].index:SIZE_MAX;
}
size_t cb_index_board_order(const cb_state_index *ix,size_t n)
{ return ix && n<ix->boards?ix->board_id[n].index:SIZE_MAX; }
size_t cb_index_card_order(const cb_state_index *ix,size_t n)
{ return ix && n<ix->cards?ix->order[n].index:SIZE_MAX; }
