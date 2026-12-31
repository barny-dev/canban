#ifndef CANBAN_STATE_H
#define CANBAN_STATE_H
#include "state_validation.h"
#include "change_codec.h"
#include <stddef.h>
#include <stdint.h>

typedef struct cb_state cb_state;
/* State is private to the transaction planner/recovery. Individual changes
 * can fail after earlier changes; discard the candidate on any error. */
cb_state *cb_state_create(void);
/* Clones the index and shares immutable entity images until they are replaced. */
cb_state *cb_state_clone(const cb_state *state);
void cb_state_destroy(cb_state *state);
cb_state_status cb_state_insert_snapshot(cb_state *state, int is_card, const char *board_id,
                                          const char *card_id, yyjson_val *image);
cb_state_status cb_state_put(cb_state *state, int is_card, const char *board_id,
                              const char *card_id, yyjson_val *image);
cb_state_status cb_state_delete(cb_state *state, int is_card, const char *board_id,
                                 const char *card_id);
cb_state_status cb_state_apply_json(cb_state *state, const char *json, size_t size);
cb_state_status cb_state_validate_all(cb_state *state);
yyjson_val *cb_state_find_board(const cb_state *,const char *id);
yyjson_val *cb_state_find_card(const cb_state *,const char *id);
yyjson_val *cb_state_find_prefix(const cb_state *,const char *prefix);
yyjson_val *cb_state_find_reference(const cb_state *,const char *prefix,uint64_t number);
yyjson_val *cb_state_ordered_board(const cb_state *,size_t index);
yyjson_val *cb_state_ordered_card(const cb_state *,size_t index);
size_t cb_state_board_count(const cb_state *state);
size_t cb_state_card_count(const cb_state *state);
/* Returned images are borrowed, invalid after any modification or destruction. */
yyjson_val *cb_state_board_at(const cb_state *state,size_t index);
yyjson_val *cb_state_card_at(const cb_state *state,size_t index);
#endif
