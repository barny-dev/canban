#ifndef CANBAN_FS_H
#define CANBAN_FS_H

#include <stddef.h>
#include <stdint.h>

/* All paths are relative to the store root. Implementations must reject
 * traversal and symbolic links in every component, including the final one.
 * Handles belong to an fs instance. Close and unlock consume a valid handle
 * even when they report an error; callers must never retry it. An adapter
 * must attempt to release the resource and report any failure. A platform
 * may not guarantee release after an exceptional OS-level failure. */
typedef intptr_t cb_fs_handle;
typedef enum cb_fs_status {
    CB_FS_OK, CB_FS_NOT_FOUND, CB_FS_EXISTS, CB_FS_BUSY, CB_FS_INVALID,
    CB_FS_IO, CB_FS_UNSUPPORTED
} cb_fs_status;
typedef enum cb_fs_open_mode {
    CB_FS_READ, CB_FS_READ_WRITE, CB_FS_CREATE_EXCLUSIVE
} cb_fs_open_mode;
typedef enum cb_fs_entry_type {
    CB_FS_FILE, CB_FS_DIRECTORY, CB_FS_OTHER
} cb_fs_entry_type;
typedef cb_fs_status (*cb_fs_visit_fn)(void *ctx, const char *name, cb_fs_entry_type type);

typedef struct cb_fs {
    void *ctx;
    cb_fs_status (*open)(void *, const char *, cb_fs_open_mode, cb_fs_handle *);
    cb_fs_status (*read)(void *, cb_fs_handle, void *, size_t, size_t *);
    cb_fs_status (*write)(void *, cb_fs_handle, const void *, size_t, size_t *);
    cb_fs_status (*seek)(void *, cb_fs_handle, uint64_t);
    cb_fs_status (*truncate)(void *, cb_fs_handle, uint64_t);
    cb_fs_status (*flush)(void *, cb_fs_handle);
    cb_fs_status (*close)(void *, cb_fs_handle);
    cb_fs_status (*mkdir)(void *, const char *);
    cb_fs_status (*list)(void *, const char *, cb_fs_visit_fn, void *);
    cb_fs_status (*sync_dir)(void *, const char *);
    cb_fs_status (*replace)(void *, const char *, const char *);
    cb_fs_status (*unlink)(void *, const char *);
    cb_fs_status (*rmdir)(void *, const char *);
    cb_fs_status (*lock)(void *, const char *, cb_fs_handle *);
    cb_fs_status (*unlock)(void *, cb_fs_handle);
} cb_fs;

/* Reject empty, absolute, dot, dot-dot and empty path components. The
 * empty string is reserved to denote the root in directory-only calls. */
int cb_fs_path_valid(const char *path, int allow_root);

#endif
