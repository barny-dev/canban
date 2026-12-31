#ifndef CANBAN_STATE_INDEX_H
#define CANBAN_STATE_INDEX_H
#include "state.h"
typedef struct cb_state_index cb_state_index;
cb_state_index *cb_state_index_build(const cb_state *state);
void cb_state_index_free(cb_state_index *index);
size_t cb_index_board_id(const cb_state_index *,const char *id);
size_t cb_index_card_id(const cb_state_index *,const char *id);
size_t cb_index_board_prefix(const cb_state_index *,const char *prefix);
size_t cb_index_card_reference(const cb_state_index *,const char *prefix,uint64_t number);
size_t cb_index_board_order(const cb_state_index *,size_t position);
size_t cb_index_card_order(const cb_state_index *,size_t position);
#endif
