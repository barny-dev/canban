#ifndef CANBAN_SNAPSHOT_H
#define CANBAN_SNAPSHOT_H
#include "canban/fs.h"
#include <stddef.h>

/* The caller supplies an exclusive, same-directory temporary path and keeps
 * the journal until its checkpoint marker has been durably advanced. */
cb_fs_status cb_snapshot_write(cb_fs *fs, const char *directory,
                               const char *temporary, const char *destination,
                               const void *data, size_t size);
cb_fs_status cb_snapshot_remove(cb_fs *fs, const char *directory, const char *path);
#endif
