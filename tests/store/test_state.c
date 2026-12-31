#include "state.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <string.h>
int main(void)
{
    const char *put="{\"changes\":[{\"type\":\"board\",\"action\":\"put\",\"board_id\":\"0123456789abcdef0123456789abcdef\",\"image\":{\"id\":\"0123456789abcdef0123456789abcdef\",\"prefix\":\"CB\",\"name\":\"Board\",\"description\":\"\",\"revision\":1,\"next_card_number\":1,\"columns\":[{\"id\":\"0123456789abcdef0123456789abcdee\",\"name\":\"Backlog\"}],\"labels\":[]}}]}";
    const char *del="{\"changes\":[{\"type\":\"board\",\"action\":\"delete\",\"board_id\":\"0123456789abcdef0123456789abcdef\"}]}";
    cb_state *s=cb_state_create(); assert(s);
    assert(cb_state_apply_json(s,put,strlen(put))==CB_STATE_VALID && cb_state_board_count(s)==1);
    assert(cb_state_validate_all(s)==CB_STATE_VALID);
    assert(cb_state_apply_json(s,put,strlen(put))==CB_STATE_VALID && cb_state_board_count(s)==1);
    assert(cb_state_insert_snapshot(s,0,"0123456789abcdef0123456789abcdef",NULL,cb_state_board_at(s,0))==CB_STATE_INVALID);
    cb_state *copy=cb_state_clone(s); assert(copy && cb_state_board_count(copy)==1);
    assert(cb_state_apply_json(s,del,strlen(del))==CB_STATE_VALID && cb_state_board_count(s)==0);
    assert(cb_state_board_count(copy)==1 && cb_state_validate_all(copy)==CB_STATE_VALID);
    cb_state_destroy(copy);
    assert(cb_state_apply_json(s,del,strlen(del))==CB_STATE_VALID);
    cb_state_destroy(s); return 0;
}
