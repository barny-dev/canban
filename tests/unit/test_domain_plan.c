#include "planner.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdlib.h>
#include <string.h>
static size_t none(const void *p) { (void)p; return 0; }
static yyjson_val *missing(const void *p,size_t n) { (void)p; (void)n; return NULL; }
typedef struct fixture { yyjson_doc *board,*card; } fixture;
static size_t one(const void *p) { (void)p; return 1; }
static yyjson_val *board_at(const void *p,size_t i) { return i?NULL:yyjson_doc_get_root(((const fixture *)p)->board); }
static yyjson_val *card_at(const void *p,size_t i) { return i?NULL:yyjson_doc_get_root(((const fixture *)p)->card); }
#define SLICE(s) (cb_slice){s,sizeof(s)-1}
int main(void)
{
    int empty=0; cb_domain_view v={&empty,none,none,missing,missing};
    unsigned char ids[64]; for (size_t i=0;i<4;++i) memset(ids+i*16,(int)i+1,16);
    cb_domain_inputs in={0}; cb_domain_needed need; uint64_t actual;
    cb_command command={0}; command.kind=CB_BOARD_CREATE;
    command.as.board_create.prefix=SLICE("CB"); command.as.board_create.name=SLICE("Board");
    command.as.board_create.description=SLICE("");
    cb_domain_plan *first=NULL,*second=NULL;
    assert(cb_domain_plan_command(&v,&command,&in,&need,&first,&actual)==CB_PLAN_INPUT_REQUIRED && need==CB_DOMAIN_ID && !first);
    in.random_bytes=ids; in.id_count=4;
    assert(cb_domain_plan_command(&v,&command,&in,&need,&first,&actual)==CB_PLAN_OK && need==CB_DOMAIN_NOTHING);
    assert(cb_domain_plan_command(&v,&command,&in,&need,&second,&actual)==CB_PLAN_OK && need==CB_DOMAIN_NOTHING);
    assert(first->change_count==1 && !first->changes[0].is_card && !first->changes[0].is_delete);
    assert(!strcmp(first->changes[0].board_id,second->changes[0].board_id));
    size_t an=0,bn=0; char *ap=yyjson_mut_val_write(first->changes[0].image,0,&an);
    char *bp=yyjson_mut_val_write(second->changes[0].image,0,&bn);
    assert(ap && bp && an==bn && !memcmp(ap,bp,an)); free(ap); free(bp);
    cb_domain_plan_destroy(first); cb_domain_plan_destroy(second); first=NULL;
    unsigned char collisions[80];
    memset(collisions,1,16); memset(collisions+16,1,16);
    for (size_t i=2;i<5;++i) memset(collisions+i*16,(int)i,16);
    in.random_bytes=collisions; in.id_count=4;
    assert(cb_domain_plan_command(&v,&command,&in,&need,&first,&actual)==CB_PLAN_INPUT_REQUIRED && need==CB_DOMAIN_ID && !first);
    in.id_count=5;
    assert(cb_domain_plan_command(&v,&command,&in,&need,&first,&actual)==CB_PLAN_OK && need==CB_DOMAIN_NOTHING);
    cb_domain_plan_destroy(first); first=NULL;
    command.as.board_create.prefix=SLICE("1"); first=NULL;
    assert(cb_domain_plan_command(&v,&command,&in,&need,&first,&actual)==CB_PLAN_INVALID && !first && need==CB_DOMAIN_NOTHING);

    const char *board_id="11111111111111111111111111111111";
    const char *card_id="22222222222222222222222222222222";
    const char *board_json="{\"id\":\"11111111111111111111111111111111\",\"revision\":1,\"labels\":[]}";
    const char *card_json="{\"id\":\"22222222222222222222222222222222\",\"board_id\":\"11111111111111111111111111111111\",\"revision\":1,\"title\":\"Old\",\"updated_at\":\"2026-12-27T00:00:00Z\",\"labels\":[],\"checklist\":[]}";
    fixture f={yyjson_read(board_json,strlen(board_json),0),yyjson_read(card_json,strlen(card_json),0)};
    assert(f.board && f.card); cb_domain_view existing={&f,one,one,board_at,card_at};
    memset(&command,0,sizeof(command)); command.kind=CB_CARD_UPDATE; command.entity_id=card_id;
    command.expected=(cb_expected_revision){1,2};
    assert(cb_domain_plan_command(&existing,&command,&in,&need,&first,&actual)==CB_PLAN_CONFLICT && actual==1 && !first);
    command.expected.value=1;
    assert(cb_domain_plan_command(&existing,&command,&in,&need,&first,&actual)==CB_PLAN_OK && first->no_op && need==CB_DOMAIN_NOTHING);
    cb_domain_plan_destroy(first); first=NULL;
    cb_slice renamed=SLICE("New"); command.as.card_update.title=&renamed;
    assert(cb_domain_plan_command(&existing,&command,&in,&need,&first,&actual)==CB_PLAN_INPUT_REQUIRED && need==CB_DOMAIN_TIME && !first);
    memcpy(in.timestamp,"2026-12-27T00:00:01Z",21); in.has_timestamp=1;
    assert(cb_domain_plan_command(&existing,&command,&in,&need,&first,&actual)==CB_PLAN_OK && first->change_count==1 && first->changes[0].is_card);
    cb_domain_plan_destroy(first); first=NULL;
    memset(&command,0,sizeof(command)); command.kind=CB_BOARD_DELETE; command.board_id=board_id;
    assert(cb_domain_plan_command(&existing,&command,&in,&need,&first,&actual)==CB_PLAN_OK && first->change_count==2);
    assert(first->changes[0].is_delete && first->changes[0].is_card && !strcmp(first->changes[0].card_id,card_id));
    assert(first->changes[1].is_delete && !first->changes[1].is_card);
    cb_domain_plan_destroy(first); yyjson_doc_free(f.board); yyjson_doc_free(f.card);
    return 0;
}
