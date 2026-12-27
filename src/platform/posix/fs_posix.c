#define _DARWIN_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#include "fs_posix.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct posix_ctx { int root; } posix_ctx;
static cb_fs_status status(int e)
{
    switch (e) {
    case ENOENT: return CB_FS_NOT_FOUND;
    case EEXIST: return CB_FS_EXISTS;
    case EWOULDBLOCK: return CB_FS_BUSY;
    case EINVAL: case ELOOP: case ENOTDIR: return CB_FS_INVALID;
    default: return CB_FS_IO;
    }
}
/* Resolve each component relative to an open directory; never follow links. */
static cb_fs_status parent(posix_ctx *c, const char *path, int *out, char **leaf)
{
    *out = -1; *leaf = NULL;
    if (!cb_fs_path_valid(path, 0)) return CB_FS_INVALID;
    char *copy = strdup(path);
    if (!copy) return CB_FS_IO;
    int dir = dup(c->root);
    if (dir < 0) { free(copy); return CB_FS_IO; }
    char *part = copy;
    char *slash;
    while ((slash = strchr(part, '/')) != NULL) {
        *slash = 0;
        int next = openat(dir, part, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (next < 0) { cb_fs_status s = status(errno); close(dir); free(copy); return s; }
        close(dir); dir = next; part = slash + 1;
    }
    *leaf = strdup(part);
    free(copy);
    if (!*leaf) { close(dir); return CB_FS_IO; }
    *out = dir;
    return CB_FS_OK;
}
static cb_fs_status file_open(void *v, const char *path, cb_fs_open_mode mode, cb_fs_handle *out)
{
    if (out) *out = -1;
    if (!v || !out) return CB_FS_INVALID;
    int flags;
    switch (mode) {
    case CB_FS_READ: flags = O_RDONLY; break;
    case CB_FS_READ_WRITE: flags = O_RDWR; break;
    case CB_FS_CREATE_EXCLUSIVE: flags = O_RDWR | O_CREAT | O_EXCL; break;
    default: return CB_FS_INVALID;
    }
    int dir; char *leaf; cb_fs_status s = parent(v, path, &dir, &leaf);
    if (s != CB_FS_OK) return s;
    int fd = openat(dir, leaf, flags | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK, 0600);
    int e = errno; free(leaf); close(dir);
    if (fd < 0) return status(e);
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode)) { close(fd); return CB_FS_INVALID; }
    *out = (cb_fs_handle)fd;
    return CB_FS_OK;
}
static cb_fs_status file_read(void *v, cb_fs_handle h, void *b, size_t n, size_t *done)
{
    (void)v; if (done) *done = 0; if (!done || (!b && n)) return CB_FS_INVALID;
    ssize_t r; do { r = read((int)h, b, n > (size_t)SSIZE_MAX ? (size_t)SSIZE_MAX : n); } while (r < 0 && errno == EINTR);
    if (r < 0) return status(errno);
    *done = (size_t)r;
    return CB_FS_OK;
}
static cb_fs_status file_write(void *v, cb_fs_handle h, const void *b, size_t n, size_t *done)
{
    (void)v; if (done) *done = 0; if (!done || (!b && n)) return CB_FS_INVALID;
    ssize_t r; do { r = write((int)h, b, n > (size_t)SSIZE_MAX ? (size_t)SSIZE_MAX : n); } while (r < 0 && errno == EINTR);
    if (r < 0) return status(errno);
    *done = (size_t)r;
    return CB_FS_OK;
}
static cb_fs_status file_seek(void *v, cb_fs_handle h, uint64_t n)
{
    (void)v; off_t p = (off_t)n; if (p < 0 || (uint64_t)p != n) return CB_FS_INVALID;
    return lseek((int)h, p, SEEK_SET) == (off_t)-1 ? status(errno) : CB_FS_OK;
}
static cb_fs_status file_truncate(void *v, cb_fs_handle h, uint64_t n)
{
    (void)v; off_t p = (off_t)n; if (p < 0 || (uint64_t)p != n) return CB_FS_INVALID;
    return ftruncate((int)h, p) ? status(errno) : CB_FS_OK;
}
static cb_fs_status file_flush(void *v, cb_fs_handle h)
{
    (void)v; int r; do { r = fsync((int)h); } while (r && errno == EINTR);
    return r ? status(errno) : CB_FS_OK;
}
static cb_fs_status file_close(void *v, cb_fs_handle h)
{ (void)v; return close((int)h) ? status(errno) : CB_FS_OK; }
static cb_fs_status make_dir(void *v, const char *path)
{
    int d; char *leaf; cb_fs_status s = parent(v,path,&d,&leaf); if (s) return s;
    int r = mkdirat(d,leaf,0700), e = errno; free(leaf); close(d); return r ? status(e) : CB_FS_OK;
}
static cb_fs_status open_dir(posix_ctx *c, const char *path, int *out)
{
    *out = -1;
    if (!cb_fs_path_valid(path, 1)) return CB_FS_INVALID;
    if (!*path) {
        *out=openat(c->root,".",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
        return *out < 0 ? status(errno) : CB_FS_OK;
    }
    int d; char *leaf; cb_fs_status s = parent(c,path,&d,&leaf); if (s) return s;
    int fd = openat(d,leaf,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC), e=errno;
    free(leaf); close(d); if (fd < 0) return status(e); *out=fd; return CB_FS_OK;
}
static cb_fs_status list_dir(void *v, const char *path, cb_fs_visit_fn visit, void *ctx)
{
    if (!visit) return CB_FS_INVALID;
    int fd; cb_fs_status s = open_dir(v,path,&fd); if (s) return s;
    DIR *dir = fdopendir(fd); if (!dir) { close(fd); return CB_FS_IO; }
    struct dirent *entry; errno = 0;
    while ((entry = readdir(dir))) {
        if (!strcmp(entry->d_name,".") || !strcmp(entry->d_name,"..")) continue;
        struct stat st;
        if (fstatat(fd,entry->d_name,&st,AT_SYMLINK_NOFOLLOW)) { s=status(errno); break; }
        cb_fs_entry_type t = S_ISREG(st.st_mode) ? CB_FS_FILE : S_ISDIR(st.st_mode) ? CB_FS_DIRECTORY : CB_FS_OTHER;
        s=visit(ctx,entry->d_name,t); if (s) break;
        errno = 0;
    }
    if (!entry && errno && s == CB_FS_OK) s=status(errno);
    if (closedir(dir) && s == CB_FS_OK) s=CB_FS_IO;
    return s;
}
static cb_fs_status sync_dir(void *v, const char *path)
{
    int fd; cb_fs_status s=open_dir(v,path,&fd); if (s) return s;
    s=file_flush(v,fd); if (close(fd) && s == CB_FS_OK) s=CB_FS_IO; return s;
}
static cb_fs_status remove_path(void *v, const char *path, int flags)
{
    int d; char *leaf; cb_fs_status s=parent(v,path,&d,&leaf); if (s) return s;
    struct stat st; int r=fstatat(d,leaf,&st,AT_SYMLINK_NOFOLLOW), e=errno;
    if (!r && (S_ISLNK(st.st_mode) || (flags ? !S_ISDIR(st.st_mode) : !S_ISREG(st.st_mode)))) { free(leaf); close(d); return CB_FS_INVALID; }
    if (!r) { r=unlinkat(d,leaf,flags); e=errno; }
    free(leaf); close(d); return r ? status(e) : CB_FS_OK;
}
static cb_fs_status unlink_file(void *v,const char *p) { return remove_path(v,p,0); }
static cb_fs_status remove_dir(void *v,const char *p) { return remove_path(v,p,AT_REMOVEDIR); }
static cb_fs_status replace_file(void *v,const char *from,const char *to)
{
    int a,b; char *x,*y; cb_fs_status s=parent(v,from,&a,&x); if (s) return s;
    s=parent(v,to,&b,&y); if (s) { close(a); free(x); return s; }
    struct stat sa,sb,st; int r=0, e=0;
    if (fstat(a,&sa) || fstat(b,&sb) || sa.st_dev != sb.st_dev || sa.st_ino != sb.st_ino) s=CB_FS_INVALID;
    else if (fstatat(a,x,&st,AT_SYMLINK_NOFOLLOW) || !S_ISREG(st.st_mode)) s=CB_FS_INVALID;
    else if (fstatat(b,y,&st,AT_SYMLINK_NOFOLLOW) == 0 && !S_ISREG(st.st_mode)) s=CB_FS_INVALID;
    else { r=renameat(a,x,b,y); e=errno; }
    free(x); free(y); close(a); close(b); if (s) return s; return r ? status(e) : CB_FS_OK;
}
static cb_fs_status lock_file(void *v,const char *path,cb_fs_handle *out)
{
    cb_fs_status s=file_open(v,path,CB_FS_READ_WRITE,out);
    if (s == CB_FS_NOT_FOUND) { s=file_open(v,path,CB_FS_CREATE_EXCLUSIVE,out); if (s == CB_FS_EXISTS) s=file_open(v,path,CB_FS_READ_WRITE,out); }
    if (s) return s;
    if (flock((int)*out,LOCK_EX|LOCK_NB)) { int e=errno; close((int)*out); *out=-1; return status(e); }
    return CB_FS_OK;
}
static cb_fs_status unlock_file(void *v,cb_fs_handle h)
{ (void)v; int r=flock((int)h,LOCK_UN), e=errno; if (close((int)h) && !r) return CB_FS_IO; return r ? status(e) : CB_FS_OK; }
cb_fs_status cb_posix_fs_create(const char *root, cb_fs *out)
{
    if (out) memset(out,0,sizeof(*out));
    if (!root || !out) return CB_FS_INVALID;
    int fd=open(root,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC); if (fd<0) return status(errno);
    posix_ctx *c=malloc(sizeof(*c)); if (!c) { close(fd); return CB_FS_IO; } c->root=fd;
    *out=(cb_fs){c,file_open,file_read,file_write,file_seek,file_truncate,file_flush,file_close,make_dir,list_dir,sync_dir,replace_file,unlink_file,remove_dir,lock_file,unlock_file};
    return CB_FS_OK;
}
void cb_posix_fs_destroy(cb_fs *fs)
{ if (fs && fs->ctx) { posix_ctx *c=fs->ctx; close(c->root); free(c); memset(fs,0,sizeof(*fs)); } }
