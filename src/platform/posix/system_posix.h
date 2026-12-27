#ifndef CANBAN_SYSTEM_POSIX_H
#define CANBAN_SYSTEM_POSIX_H
#include "canban/fs.h"
#include <stddef.h>
/* Callback signatures support injection of deterministic test sources. */
cb_fs_status cb_posix_random(void *ctx, unsigned char *out, size_t length);
cb_fs_status cb_posix_clock(void *ctx, char out[21]);
cb_fs_status cb_posix_monotonic(void *ctx, uint64_t *seconds);
#endif
