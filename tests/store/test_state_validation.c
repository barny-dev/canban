#include "state_validation.h"
#include "state.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <string.h>
static yyjson_doc *read_doc(const char *text)
{ yyjson_doc *doc=yyjson_read(text,strlen(text),0); assert(doc); return doc; }
int main(void)
{
    const char *b="{\"id\":\"00000000000000000000000000000001\",\"prefix\":\"CB\",\"name\":\"Canban\",\"description\":\"\",\"revision\":1,\"next_card_number\":3,\"columns\":[{\"id\":\"00000000000000000000000000000003\",\"name\":\"Backlog\",\"wip_limit\":1}],\"labels\":[]}";
    const char *c="{\"id\":\"00000000000000000000000000000002\",\"board_id\":\"00000000000000000000000000000001\",\"number\":1,\"title\":\"Task\",\"description\":\"\",\"column_id\":\"00000000000000000000000000000003\",\"position\":1024,\"labels\":[],\"assignee\":null,\"priority\":\"normal\",\"due_date\":null,\"created_at\":\"2026-12-27T00:00:00Z\",\"updated_at\":\"2026-12-27T00:00:00Z\",\"revision\":1,\"checklist\":[]}";
    const char *c2="{\"id\":\"00000000000000000000000000000004\",\"board_id\":\"00000000000000000000000000000001\",\"number\":2,\"title\":\"Task 2\",\"description\":\"\",\"column_id\":\"00000000000000000000000000000003\",\"position\":2048,\"labels\":[],\"assignee\":null,\"priority\":null,\"due_date\":null,\"created_at\":\"2026-12-27T00:00:00Z\",\"updated_at\":\"2026-12-27T00:00:00Z\",\"revision\":1}";
    yyjson_doc *bd=read_doc(b),*cd=read_doc(c),*cd2=read_doc(c2);
    yyjson_val *boards[]={yyjson_doc_get_root(bd)};
    yyjson_val *cards[]={yyjson_doc_get_root(cd),yyjson_doc_get_root(cd2)};
    cb_state *state=cb_state_create(); assert(state);
    assert(cb_state_insert_snapshot(state,0,"00000000000000000000000000000001",NULL,boards[0])==CB_STATE_VALID);
    assert(cb_state_insert_snapshot(state,1,"00000000000000000000000000000001","00000000000000000000000000000002",cards[0])==CB_STATE_VALID);
    assert(cb_state_validate_all(state)==CB_STATE_VALID);
    assert(cb_state_find_prefix(state,"cb") && cb_state_find_reference(state,"cB",1));
    assert(cb_state_find_board(state,"00000000000000000000000000000001"));
    assert(cb_state_find_card(state,"00000000000000000000000000000002"));
    assert(cb_state_ordered_board(state,0) && cb_state_ordered_card(state,0));
    assert(!cb_state_find_reference(state,"CB",2));
    const char *b_other="{\"id\":\"00000000000000000000000000000005\",\"prefix\":\"OT\",\"name\":\"Other\",\"description\":\"\",\"revision\":1,\"next_card_number\":2,\"columns\":[{\"id\":\"00000000000000000000000000000006\",\"name\":\"Backlog\"}],\"labels\":[]}";
    const char *c_other="{\"id\":\"00000000000000000000000000000002\",\"board_id\":\"00000000000000000000000000000005\",\"number\":1,\"title\":\"Reused\",\"description\":\"\",\"column_id\":\"00000000000000000000000000000006\",\"position\":1024,\"labels\":[],\"assignee\":null,\"priority\":\"normal\",\"due_date\":null,\"created_at\":\"2026-12-27T00:00:00Z\",\"updated_at\":\"2026-12-27T00:00:00Z\",\"revision\":1,\"checklist\":[]}";
    yyjson_doc *bd_other=read_doc(b_other),*cd_other=read_doc(c_other);
    const char *other="00000000000000000000000000000005",*old="00000000000000000000000000000001",*card="00000000000000000000000000000002";
    assert(cb_state_insert_snapshot(state,0,other,NULL,yyjson_doc_get_root(bd_other))==CB_STATE_VALID);
    assert(cb_state_insert_snapshot(state,1,other,card,yyjson_doc_get_root(cd_other))==CB_STATE_VALID);
    assert(cb_state_insert_snapshot(state,1,other,card,yyjson_doc_get_root(cd_other))==CB_STATE_INVALID);
    assert(cb_state_validate_all(state)==CB_STATE_INVALID);
    assert(cb_state_delete(state,1,old,card)==CB_STATE_VALID);
    assert(cb_state_delete(state,1,old,card)==CB_STATE_VALID);
    assert(cb_state_validate_all(state)==CB_STATE_VALID);
    assert(!strcmp(yyjson_get_str(yyjson_obj_get(cb_state_find_card(state,card),"board_id")),other));
    yyjson_doc_free(bd_other); yyjson_doc_free(cd_other);
    cb_state_destroy(state);
    const char *collision="{\"id\":\"00000000000000000000000000000001\",\"prefix\":\"CB\",\"name\":\"Board\",\"description\":\"\",\"revision\":1,\"next_card_number\":1,\"columns\":[{\"id\":\"00000000000000000000000000000001\",\"name\":\"Backlog\"}],\"labels\":[]}";
    yyjson_doc *collision_doc=read_doc(collision); yyjson_val *collision_board[]={yyjson_doc_get_root(collision_doc)};
    assert(cb_state_validate(collision_board,1,NULL,0)==CB_STATE_INVALID); yyjson_doc_free(collision_doc);
    assert(cb_state_validate(NULL,0,NULL,0)==CB_STATE_VALID);
    assert(cb_state_validate(boards,1,cards,1)==CB_STATE_VALID);
    assert(cb_state_validate(boards,1,cards,2)==CB_STATE_INVALID); /* WIP limit */
    assert(cb_state_validate(NULL,0,cards,1)==CB_STATE_INVALID); /* missing board */
    yyjson_val *duplicate[]={cards[0],cards[0]};
    assert(cb_state_validate(boards,1,duplicate,2)==CB_STATE_INVALID);
    yyjson_doc_free(bd); yyjson_doc_free(cd); yyjson_doc_free(cd2); return 0;
}
