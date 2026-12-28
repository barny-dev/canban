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
    char ids[132]; for (size_t i=0;i<4;++i) { memset(ids+i*33,(int)('1'+i),32); ids[i*33+32]=0; }
    cb_domain_inputs in={0}; cb_domain_needed need; uint64_t actual;
    cb_command command={0}; command.kind=CB_BOARD_CREATE;
    command.as.board_create.prefix=SLICE("CB"); command.as.board_create.name=SLICE("Board");
    command.as.board_create.description=SLICE("");
    cb_domain_plan *first=NULL,*second=NULL;
    assert(cb_domain_plan_command(&v,&command,&in,&need,&first,&actual)==CB_PLAN_INPUT_REQUIRED && need==CB_DOMAIN_ID && !first);
    in.ids=ids; in.id_count=4;
    assert(cb_domain_plan_command(&v,&command,&in,&need,&first,&actual)==CB_PLAN_OK && need==CB_DOMAIN_NOTHING);
    assert(cb_domain_plan_command(&v,&command,&in,&need,&second,&actual)==CB_PLAN_OK && need==CB_DOMAIN_NOTHING);
    assert(first->sequence==1 && first->change_count==1 && !first->changes[0].is_card && !first->changes[0].is_delete);
    assert(!strcmp(first->changes[0].board_id,second->changes[0].board_id));
    size_t an=0,bn=0; char *ap=yyjson_mut_val_write(first->changes[0].image,0,&an);
    char *bp=yyjson_mut_val_write(second->changes[0].image,0,&bn);
    assert(ap && bp && an==bn && !memcmp(ap,bp,an)); free(ap); free(bp);
    cb_domain_plan_destroy(first); cb_domain_plan_destroy(second); first=NULL;
    char collisions[165];
    for (size_t i=0;i<5;++i) { memset(collisions+i*33,(int)('1'+(i?i-1:0)),32); collisions[i*33+32]=0; }
    in.ids=collisions; in.id_count=4;
    assert(cb_domain_plan_command(&v,&command,&in,&need,&first,&actual)==CB_PLAN_INPUT_REQUIRED && need==CB_DOMAIN_ID && !first);
    in.id_count=5;
    assert(cb_domain_plan_command(&v,&command,&in,&need,&first,&actual)==CB_PLAN_OK && need==CB_DOMAIN_NOTHING);
    cb_domain_plan_destroy(first); first=NULL;
    in.current_sequence=UINT64_C(9007199254740991);
    assert(cb_domain_plan_command(&v,&command,&in,&need,&first,&actual)==CB_PLAN_EXHAUSTED && !first);
    in.current_sequence=0;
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
    in.current_sequence=UINT64_C(9007199254740991);
    assert(cb_domain_plan_command(&existing,&command,&in,&need,&first,&actual)==CB_PLAN_OK && first->no_op && first->sequence==in.current_sequence && need==CB_DOMAIN_NOTHING);
    in.current_sequence=0;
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
    cb_domain_plan_destroy(first); first=NULL;
    yyjson_doc_free(f.board); yyjson_doc_free(f.card);
    const char *max_board="{\"id\":\"11111111111111111111111111111111\",\"name\":\"Old\",\"revision\":9007199254740991,\"next_card_number\":1,\"columns\":[{\"id\":\"33333333333333333333333333333333\",\"name\":\"Open\"}],\"labels\":[]}";
    f.board=yyjson_read(max_board,strlen(max_board),0); f.card=NULL; assert(f.board);
    cb_domain_view only_board={&f,one,none,board_at,missing};
    memset(&command,0,sizeof(command)); command.kind=CB_BOARD_UPDATE; command.board_id=board_id;
    command.as.board_update.name=&renamed;
    assert(cb_domain_plan_command(&only_board,&command,&in,&need,&first,&actual)==CB_PLAN_EXHAUSTED && !first);
    memset(&command,0,sizeof(command)); command.kind=CB_CARD_CREATE; command.board_id=board_id;
    command.as.card_create.column_id="33333333333333333333333333333333";
    command.as.card_create.title=SLICE("Task"); command.as.card_create.description=SLICE("");
    assert(cb_domain_plan_command(&only_board,&command,&in,&need,&first,&actual)==CB_PLAN_EXHAUSTED && !first);
    const char *max_card="{\"id\":\"22222222222222222222222222222222\",\"board_id\":\"11111111111111111111111111111111\",\"revision\":9007199254740991,\"title\":\"Old\",\"labels\":[],\"checklist\":[]}";
    f.card=yyjson_read(max_card,strlen(max_card),0); assert(f.card);
    memset(&command,0,sizeof(command)); command.kind=CB_CARD_UPDATE; command.entity_id=card_id;
    command.as.card_update.title=&renamed;
    assert(cb_domain_plan_command(&existing,&command,&in,&need,&first,&actual)==CB_PLAN_EXHAUSTED && !first);
    yyjson_doc_free(f.card); yyjson_doc_free(f.board);
    const char *max_number="{\"id\":\"11111111111111111111111111111111\",\"revision\":1,\"next_card_number\":9007199254740991,\"columns\":[{\"id\":\"33333333333333333333333333333333\",\"name\":\"Open\"}],\"labels\":[]}";
    f.board=yyjson_read(max_number,strlen(max_number),0); assert(f.board);
    memset(&command,0,sizeof(command)); command.kind=CB_CARD_CREATE; command.board_id=board_id;
    command.as.card_create.column_id="33333333333333333333333333333333";
    command.as.card_create.title=SLICE("Task"); command.as.card_create.description=SLICE("");
    assert(cb_domain_plan_command(&only_board,&command,&in,&need,&first,&actual)==CB_PLAN_EXHAUSTED && !first);
    yyjson_doc_free(f.board);
    return 0;
}

