#ifndef CANBAN_SNAPSHOT_LOAD_H
#define CANBAN_SNAPSHOT_LOAD_H
#include "canban/fs.h"
#include "state.h"
#include <stddef.h>
typedef enum cb_load_status { CB_LOAD_OK, CB_LOAD_CORRUPT, CB_LOAD_IO, CB_LOAD_NO_MEMORY } cb_load_status;
typedef struct cb_owned_temps { char **paths; size_t len,capacity; } cb_owned_temps;
/* Account for a raw input chunk without allowing the scan limit to overflow. */
int cb_snapshot_account_raw(uint64_t *total,size_t chunk_size);
/* Loads images independently. A later journal replay and whole-state validation
 * are required before the state is usable. Discard state on any error. */
cb_load_status cb_snapshot_load(cb_fs *fs,cb_state *state,cb_owned_temps *temps);
cb_load_status cb_snapshot_clean_temps(cb_fs *fs,const cb_owned_temps *temps);
void cb_owned_temps_free(cb_owned_temps *temps);
#endif
