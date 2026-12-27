#ifndef CANBAN_POSIX_H
#define CANBAN_POSIX_H
#include "canban/store.h"
/* root is an existing local directory; do not use a network or synced mount.
 * The final root path component and all managed descendants reject symlinks. */
cb_fs_status cb_posix_fs_create(const char *root,cb_fs *out);
void cb_posix_fs_destroy(cb_fs *fs);
cb_fs_status cb_posix_random(void *ctx,unsigned char *out,size_t length);
cb_fs_status cb_posix_clock(void *ctx,char out[21]);
cb_fs_status cb_posix_monotonic(void *ctx,uint64_t *seconds);
#endif
