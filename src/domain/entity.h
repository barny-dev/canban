#ifndef CANBAN_ENTITY_H
#define CANBAN_ENTITY_H
#include <yyjson.h>
/* Validate an entity image independently of other entities. Referential,
 * cross-entity uniqueness, and WIP checks run once replay has completed. */
int cb_entity_valid_config(yyjson_val *config);
int cb_entity_valid_board(yyjson_val *image,const char *board_id);
int cb_entity_valid_card(yyjson_val *image,const char *board_id,const char *card_id);
#endif
