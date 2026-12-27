#include "state_validation.h"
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
    assert(cb_state_validate(NULL,0,NULL,0)==CB_STATE_VALID);
    assert(cb_state_validate(boards,1,cards,1)==CB_STATE_VALID);
    assert(cb_state_validate(boards,1,cards,2)==CB_STATE_INVALID); /* WIP limit */
    assert(cb_state_validate(NULL,0,cards,1)==CB_STATE_INVALID); /* missing board */
    yyjson_val *duplicate[]={cards[0],cards[0]};
    assert(cb_state_validate(boards,1,duplicate,2)==CB_STATE_INVALID);
    yyjson_doc_free(bd); yyjson_doc_free(cd); yyjson_doc_free(cd2); return 0;
}
