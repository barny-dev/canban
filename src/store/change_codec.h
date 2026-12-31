#ifndef CANBAN_CHANGE_CODEC_H
#define CANBAN_CHANGE_CODEC_H
#include <stddef.h>
#include <yyjson.h>

typedef enum cb_change_status {
    CB_CHANGE_OK, CB_CHANGE_INVALID, CB_CHANGE_NO_MEMORY, CB_CHANGE_VISITOR_ERROR
} cb_change_status;
typedef struct cb_change {
    int is_card;
    int is_delete;
    char board_id[33];
    char card_id[33];
    yyjson_val *image; /* borrowed until the visitor returns */
} cb_change;
typedef cb_change_status (*cb_change_visitor)(void *, const cb_change *);
/* Checks the transaction envelope and unique keys before invoking the visitor.
 * Image-specific fields and domain invariants are checked by the visitor. */
cb_change_status cb_change_validate_image(void *ctx, const cb_change *change);
cb_change_status cb_changes_visit(const char *json, size_t size,
                                  cb_change_visitor visitor, void *ctx);
#endif
