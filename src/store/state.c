#include "state.h"
#include "entity.h"
#include "validation.h"
#include <stdlib.h>
#include <string.h>

typedef struct shared_image { yyjson_doc *doc; size_t refs; } shared_image;
typedef struct entry { char board[33], card[33]; shared_image *value; } entry;
typedef struct collection { entry *items; size_t len,capacity; } collection;
struct cb_state { collection boards,cards; };
cb_state *cb_state_create(void) { return calloc(1,sizeof(cb_state)); }
static void release(shared_image *value)
{ if (value && --value->refs==0) { yyjson_doc_free(value->doc); free(value); } }
static void free_collection(collection *c)
{ for (size_t i=0;i<c->len;++i) release(c->items[i].value); free(c->items); }
static int clone_collection(collection *out,const collection *in)
{
    if (!in->len) return 1;
    if (in->len>SIZE_MAX/sizeof(*out->items)) return 0;
    out->items=malloc(in->len*sizeof(*out->items)); if (!out->items) return 0;
    out->capacity=in->len;
    for (size_t i=0;i<in->len;++i) {
        if (in->items[i].value->refs==SIZE_MAX) return 0;
        out->items[i]=in->items[i]; ++out->items[i].value->refs; ++out->len;
    }
    return 1;
}
cb_state *cb_state_clone(const cb_state *state)
{
    if (!state) return NULL;
    cb_state *copy=cb_state_create(); if (!copy) return NULL;
    if (!clone_collection(&copy->boards,&state->boards) || !clone_collection(&copy->cards,&state->cards)) {
        cb_state_destroy(copy); return NULL;
    }
    return copy;
}
void cb_state_destroy(cb_state *s)
{ if (s) { free_collection(&s->boards); free_collection(&s->cards); free(s); } }
static size_t find(const collection *c,const char *id,int is_card)
{
    for (size_t i=0;i<c->len;++i) if (!strcmp(is_card?c->items[i].card:c->items[i].board,id)) return i;
    return c->len;
}
cb_state_status cb_state_put(cb_state *s,int card,const char *board,const char *id,yyjson_val *image)
{
    if (!s || (card!=0 && card!=1) || !board || !cb_valid_id(board,strlen(board)) ||
        (card && (!id || !cb_valid_id(id,strlen(id)))) ||
        !(card?cb_entity_valid_card(image,board,id):cb_entity_valid_board(image,board))) return CB_STATE_INVALID;
    size_t size=0; char *text=yyjson_val_write(image,0,&size);
    if (!text) return CB_STATE_NO_MEMORY;
    yyjson_doc *doc=yyjson_read(text,size,0); free(text);
    if (!doc) return CB_STATE_NO_MEMORY;
    shared_image *value=malloc(sizeof(*value));
    if (!value) { yyjson_doc_free(doc); return CB_STATE_NO_MEMORY; }
    value->doc=doc; value->refs=1;
    collection *c=card?&s->cards:&s->boards;
    size_t index=find(c,card?id:board,card);
    if (index==c->len && c->len==c->capacity) {
        if (c->capacity>SIZE_MAX/2/sizeof(entry)) { release(value); return CB_STATE_NO_MEMORY; }
        size_t cap=c->capacity?c->capacity*2:8;
        entry *grown=realloc(c->items,cap*sizeof(*grown));
        if (!grown) { release(value); return CB_STATE_NO_MEMORY; }
        c->items=grown; c->capacity=cap;
    }
    if (index<c->len && card && strcmp(c->items[index].board,board)) { release(value); return CB_STATE_INVALID; }
    if (index<c->len) release(c->items[index].value); else ++c->len;
    entry *e=&c->items[index]; memcpy(e->board,board,33);
    if (card) memcpy(e->card,id,33); else e->card[0]='\0';
    e->value=value; return CB_STATE_VALID;
}
cb_state_status cb_state_insert_snapshot(cb_state *s,int card,const char *board,const char *id,yyjson_val *image)
{
    if (!s || (card!=0 && card!=1) || !board || (card && !id)) return CB_STATE_INVALID;
    collection *c=card?&s->cards:&s->boards;
    if (find(c,card?id:board,card)!=c->len) return CB_STATE_INVALID;
    return cb_state_put(s,card,board,id,image);
}
cb_state_status cb_state_delete(cb_state *s,int card,const char *board,const char *id)
{
    if (!s || (card!=0 && card!=1) || !board || !cb_valid_id(board,strlen(board)) ||
        (card && (!id || !cb_valid_id(id,strlen(id))))) return CB_STATE_INVALID;
    collection *c=card?&s->cards:&s->boards; size_t index=find(c,card?id:board,card);
    if (index==c->len) return CB_STATE_VALID;
    if (card && strcmp(c->items[index].board,board)) return CB_STATE_INVALID;
    release(c->items[index].value); c->items[index]=c->items[--c->len]; return CB_STATE_VALID;
}
static cb_change_status apply(void *ctx,const cb_change *change)
{
    cb_state_status s=change->is_delete ? cb_state_delete(ctx,change->is_card,change->board_id,change->card_id)
        : cb_state_put(ctx,change->is_card,change->board_id,change->card_id,change->image);
    return s==CB_STATE_VALID?CB_CHANGE_OK:s==CB_STATE_NO_MEMORY?CB_CHANGE_NO_MEMORY:CB_CHANGE_INVALID;
}
cb_state_status cb_state_apply_json(cb_state *state,const char *json,size_t size)
{
    if (!state) return CB_STATE_INVALID;
    cb_change_status s=cb_changes_visit(json,size,apply,state);
    return s==CB_CHANGE_OK?CB_STATE_VALID:s==CB_CHANGE_NO_MEMORY?CB_STATE_NO_MEMORY:CB_STATE_INVALID;
}
cb_state_status cb_state_validate_all(const cb_state *state)
{
    if (!state) return CB_STATE_INVALID;
    size_t bn=state->boards.len,cn=state->cards.len;
    if (bn>SIZE_MAX/sizeof(yyjson_val *) || cn>SIZE_MAX/sizeof(yyjson_val *)) return CB_STATE_NO_MEMORY;
    yyjson_val **boards=bn?malloc(bn*sizeof(*boards)):NULL,**cards=cn?malloc(cn*sizeof(*cards)):NULL;
    if ((bn && !boards) || (cn && !cards)) { free(boards); free(cards); return CB_STATE_NO_MEMORY; }
    for (size_t i=0;i<bn;++i) boards[i]=yyjson_doc_get_root(state->boards.items[i].value->doc);
    for (size_t i=0;i<cn;++i) cards[i]=yyjson_doc_get_root(state->cards.items[i].value->doc);
    cb_state_status result=cb_state_validate(boards,bn,cards,cn);
    free(boards); free(cards); return result;
}
size_t cb_state_board_count(const cb_state *s) { return s?s->boards.len:0; }
size_t cb_state_card_count(const cb_state *s) { return s?s->cards.len:0; }
yyjson_val *cb_state_board_at(const cb_state *s,size_t i)
{ return s && i<s->boards.len?yyjson_doc_get_root(s->boards.items[i].value->doc):NULL; }
yyjson_val *cb_state_card_at(const cb_state *s,size_t i)
{ return s && i<s->cards.len?yyjson_doc_get_root(s->cards.items[i].value->doc):NULL; }
