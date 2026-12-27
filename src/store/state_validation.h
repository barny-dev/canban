#ifndef CANBAN_STATE_VALIDATION_H
#define CANBAN_STATE_VALIDATION_H
#include <stddef.h>
#include <yyjson.h>
typedef enum cb_state_status { CB_STATE_VALID, CB_STATE_INVALID, CB_STATE_NO_MEMORY } cb_state_status;
/* All values are borrowed immutable images. Run only on a complete candidate
 * state, after replaying all changes rather than during partial materialization. */
cb_state_status cb_state_validate(yyjson_val *const *boards,size_t board_count,
                                  yyjson_val *const *cards,size_t card_count);
#endif
