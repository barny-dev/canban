#ifndef CANBAN_FS_POSIX_H
#define CANBAN_FS_POSIX_H
#include "canban/fs.h"
/* Root must already exist and must not be a symlink. */
cb_fs_status cb_posix_fs_create(const char *root, cb_fs *out);
void cb_posix_fs_destroy(cb_fs *fs);
#endif
