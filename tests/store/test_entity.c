#include "entity.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <string.h>
static int board(const char *text)
{
    yyjson_doc *doc=yyjson_read(text,strlen(text),0); assert(doc);
    int valid=cb_entity_valid_board(yyjson_doc_get_root(doc),"00000000000000000000000000000001");
    yyjson_doc_free(doc); return valid;
}
static int card(const char *text)
{
    yyjson_doc *doc=yyjson_read(text,strlen(text),0); assert(doc);
    int valid=cb_entity_valid_card(yyjson_doc_get_root(doc),"00000000000000000000000000000001","00000000000000000000000000000002");
    yyjson_doc_free(doc); return valid;
}
int main(void)
{
    const char *b="{\"id\":\"00000000000000000000000000000001\",\"prefix\":\"CB\",\"name\":\"Canban\",\"description\":\"\",\"revision\":1,\"next_card_number\":1,\"columns\":[{\"id\":\"00000000000000000000000000000003\",\"name\":\"Backlog\",\"wip_limit\":null}],\"labels\":[]}";
    const char *bad="{\"id\":\"00000000000000000000000000000001\",\"prefix\":\"CB\",\"name\":\"Canban\",\"description\":\"\",\"revision\":1,\"next_card_number\":1,\"columns\":[],\"labels\":[]}";
    const char *c="{\"id\":\"00000000000000000000000000000002\",\"board_id\":\"00000000000000000000000000000001\",\"number\":1,\"title\":\"Task\",\"description\":\"\",\"column_id\":\"00000000000000000000000000000003\",\"position\":1024,\"labels\":[],\"assignee\":null,\"priority\":\"normal\",\"due_date\":\"2028-02-29\",\"created_at\":\"2026-12-27T00:00:00Z\",\"updated_at\":\"2026-12-27T00:00:00Z\",\"revision\":1,\"checklist\":[]}";
    assert(board(b)); assert(!board(bad)); assert(card(c));
    return 0;
}
