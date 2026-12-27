#include "change_codec.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <string.h>
static cb_change_status visit(void *ctx,const cb_change *c)
{ unsigned *n=ctx; ++*n; assert(c->is_card==0 && !c->is_delete && c->image); return CB_CHANGE_OK; }
int main(void)
{
    const char *valid="{\"changes\":[{\"type\":\"board\",\"action\":\"put\",\"board_id\":\"0123456789abcdef0123456789abcdef\",\"image\":{}}]}";
    const char *dupe="{\"changes\":[{\"type\":\"board\",\"action\":\"put\",\"board_id\":\"0123456789abcdef0123456789abcdef\",\"image\":{}},{\"type\":\"board\",\"action\":\"delete\",\"board_id\":\"0123456789abcdef0123456789abcdef\"}]}";
    const char *unknown="{\"changes\":[{\"type\":\"board\",\"action\":\"delete\",\"board_id\":\"0123456789abcdef0123456789abcdef\",\"foo\":1}]}";
    unsigned n=0;
    assert(cb_changes_visit(valid,strlen(valid),visit,&n)==CB_CHANGE_OK && n==1);
    n=0; assert(cb_changes_visit(dupe,strlen(dupe),visit,&n)==CB_CHANGE_INVALID && n==0);
    assert(cb_changes_visit(unknown,strlen(unknown),visit,&n)==CB_CHANGE_INVALID && n==0);
    assert(cb_changes_visit("{\"changes\":[]}",14,visit,&n)==CB_CHANGE_INVALID);
    return 0;
}
