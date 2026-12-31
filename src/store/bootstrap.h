#ifndef CANBAN_BOOTSTRAP_H
#define CANBAN_BOOTSTRAP_H
#include "canban/store.h"
#include <stddef.h>
#include <stdint.h>

/* Initializes only an empty root. The lock handle is transferred on success;
 * on any failure it is released and interrupted initialization is left intact. */
cb_fs_status cb_bootstrap_create(cb_fs *fs, cb_random_fn random_bytes, void *random_ctx,
                                  cb_fs_handle *lock_out);
#endif
