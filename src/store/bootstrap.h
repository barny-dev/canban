#ifndef CANBAN_BOOTSTRAP_H
#define CANBAN_BOOTSTRAP_H
#include "canban/fs.h"
#include <stddef.h>
#include <stdint.h>

typedef cb_fs_status (*cb_random_fn)(void *ctx, unsigned char *out, size_t length);
/* Initializes only an empty root. The lock handle is transferred on success;
 * on any failure it is released and interrupted initialization is left intact. */
cb_fs_status cb_bootstrap_create(cb_fs *fs, cb_random_fn random_bytes, void *random_ctx,
                                  cb_fs_handle *lock_out);
#endif
