#include "snapshot.h"
#include <string.h>

static int child_of(const char *dir, const char *path)
{
    size_t n;
    if (!cb_fs_path_valid(dir,1) || !cb_fs_path_valid(path,0)) return 0;
    n=strlen(dir);
    if (!n) return strchr(path,'/')==NULL;
    return strncmp(dir,path,n)==0 && path[n]=='/' && path[n+1] && strchr(path+n+1,'/')==NULL;
}
static int owned_temporary(const char *directory,const char *path)
{
    const char *leaf=strrchr(path,'/'); leaf=leaf?leaf+1:path;
    if (!*directory && (!strcmp(leaf,".database.json.init.tmp") ||
                        !strcmp(leaf,".database.json.checkpoint.tmp"))) return 1;
    const char *prefix=".canban-tmp-"; size_t n=strlen(prefix);
    if (strlen(leaf)!=n+32 || memcmp(leaf,prefix,n)) return 0;
    for (size_t i=n;i<n+32;++i)
        if (!((leaf[i]>='0' && leaf[i]<='9') || (leaf[i]>='a' && leaf[i]<='f'))) return 0;
    return 1;
}
cb_fs_status cb_snapshot_write(cb_fs *fs, const char *directory,
                               const char *temporary, const char *destination,
                               const void *data, size_t size)
{
    if (!fs || !fs->open || !fs->write || !fs->flush || !fs->close || !fs->replace ||
        !fs->unlink || !fs->sync_dir || (!data && size) || !directory || !temporary ||
        !destination || !child_of(directory,temporary) || !owned_temporary(directory,temporary) || !child_of(directory,destination) ||
        !strcmp(temporary,destination)) return CB_FS_INVALID;
    cb_fs_handle h; cb_fs_status s=fs->open(fs->ctx,temporary,CB_FS_CREATE_EXCLUSIVE,&h);
    if (s != CB_FS_OK) return s;
    const unsigned char *p=data; size_t left=size;
    while (left) {
        size_t n=0; s=fs->write(fs->ctx,h,p,left,&n);
        if (s != CB_FS_OK) break;
        if (!n || n>left) { s=CB_FS_IO; break; }
        p+=n; left-=n;
    }
    if (s==CB_FS_OK) s=fs->flush(fs->ctx,h);
    cb_fs_status closed=fs->close(fs->ctx,h);
    if (s==CB_FS_OK) s=closed;
    if (s!=CB_FS_OK) { (void)fs->unlink(fs->ctx,temporary); return s; }
    s=fs->replace(fs->ctx,temporary,destination);
    if (s!=CB_FS_OK) { (void)fs->unlink(fs->ctx,temporary); return s; }
    return fs->sync_dir(fs->ctx,directory);
}
cb_fs_status cb_snapshot_remove(cb_fs *fs, const char *directory, const char *path)
{
    if (!fs || !fs->unlink || !fs->sync_dir || !directory || !path || !child_of(directory,path))
        return CB_FS_INVALID;
    cb_fs_status s=fs->unlink(fs->ctx,path);
    if (s!=CB_FS_OK && s!=CB_FS_NOT_FOUND) return s;
    return fs->sync_dir(fs->ctx,directory);
}
