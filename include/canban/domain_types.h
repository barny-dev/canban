#ifndef CANBAN_DOMAIN_TYPES_H
#define CANBAN_DOMAIN_TYPES_H
#include <stddef.h>
#include <stdint.h>

typedef struct cb_slice { const char *data; size_t length; } cb_slice;
typedef struct cb_expected_revision { int present; uint64_t value; } cb_expected_revision;
typedef struct cb_position_anchor { const char *before; const char *after; } cb_position_anchor;
typedef struct cb_limit_update { int present; uint64_t value; } cb_limit_update;
typedef struct cb_card_create_request {
    const char *column_id; cb_slice title,description;
    const char *const *labels; size_t label_count;
    const cb_slice *assignee,*priority,*due_date;
} cb_card_create_request;
typedef struct cb_optional_text_update { int present; const cb_slice *value; } cb_optional_text_update;
typedef struct cb_checklist_update_item { const char *id; cb_slice text; int completed; } cb_checklist_update_item;
typedef struct cb_card_update_request {
    const cb_slice *title,*description;
    int labels_present; const char *const *labels; size_t label_count;
    cb_optional_text_update assignee,priority,due_date;
    int checklist_present; const cb_checklist_update_item *checklist; size_t checklist_count;
} cb_card_update_request;
typedef enum cb_command_kind {
    CB_BOARD_CREATE, CB_BOARD_UPDATE, CB_BOARD_DELETE,
    CB_COLUMN_ADD, CB_COLUMN_UPDATE, CB_COLUMN_MOVE, CB_COLUMN_DELETE,
    CB_LABEL_ADD, CB_LABEL_UPDATE, CB_LABEL_DELETE,
    CB_CARD_CREATE, CB_CARD_UPDATE, CB_CARD_MOVE, CB_CARD_DELETE
} cb_command_kind;
typedef struct cb_command {
    cb_command_kind kind; const char *board_id,*entity_id;
    cb_expected_revision expected;
    union {
        struct { cb_slice prefix,name,description; const cb_slice *config_json; } board_create;
        struct { const cb_slice *name,*description; cb_optional_text_update config_json; } board_update;
        struct { cb_slice name; uint64_t wip_limit; cb_position_anchor anchor; } column_add;
        struct { const cb_slice *name; cb_limit_update limit; } column_update;
        struct { cb_position_anchor anchor; } column_move;
        struct { const char *destination; } column_delete;
        struct { cb_slice name; } label;
        cb_card_create_request card_create;
        cb_card_update_request card_update;
        struct { const char *destination; cb_position_anchor anchor; } card_move;
    } as;
} cb_command;
#endif
