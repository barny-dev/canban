#define _DARWIN_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#include "fs_posix.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static cb_fs_status count_files(void *ctx, const char *name, cb_fs_entry_type t)
{
    (void)name; if (t == CB_FS_FILE) ++*(int *)ctx; return CB_FS_OK;
}
int main(void)
{
    char root[] = "/tmp/canban-fs-XXXXXX";
    assert(mkdtemp(root));
    cb_fs fs; assert(cb_posix_fs_create(root,&fs) == CB_FS_OK);
    cb_fs_handle h, lock, lock2; size_t n; char buf[5] = {0};
    assert(fs.mkdir(fs.ctx,"journal") == CB_FS_OK);
    assert(fs.open(fs.ctx,"journal/a",CB_FS_CREATE_EXCLUSIVE,&h) == CB_FS_OK);
    assert(fs.write(fs.ctx,h,"test",4,&n) == CB_FS_OK && n == 4);
    assert(fs.flush(fs.ctx,h) == CB_FS_OK);
    assert(fs.seek(fs.ctx,h,0) == CB_FS_OK);
    assert(fs.read(fs.ctx,h,buf,4,&n) == CB_FS_OK && n == 4 && !strcmp(buf,"test"));
    assert(fs.truncate(fs.ctx,h,2) == CB_FS_OK);
    assert(fs.close(fs.ctx,h) == CB_FS_OK);
    assert(fs.open(fs.ctx,"journal/a",CB_FS_CREATE_EXCLUSIVE,&h) == CB_FS_EXISTS);
    assert(fs.replace(fs.ctx,"journal/a","journal/b") == CB_FS_OK);
    assert(fs.sync_dir(fs.ctx,"journal") == CB_FS_OK);
    int count=0; assert(fs.list(fs.ctx,"journal",count_files,&count) == CB_FS_OK && count == 1);
    assert(fs.lock(fs.ctx,"database.lock",&lock) == CB_FS_OK);
    assert(fs.lock(fs.ctx,"database.lock",&lock2) == CB_FS_BUSY);
    assert(fs.unlock(fs.ctx,lock) == CB_FS_OK);
    assert(fs.lock(fs.ctx,"database.lock",&lock2) == CB_FS_OK);
    assert(fs.unlock(fs.ctx,lock2) == CB_FS_OK);
    count=0; assert(fs.list(fs.ctx,"",count_files,&count)==CB_FS_OK && count==1);
    count=0; assert(fs.list(fs.ctx,"",count_files,&count)==CB_FS_OK && count==1);
    assert(fs.open(fs.ctx,"../escape",CB_FS_READ,&h) == CB_FS_INVALID);
    char linkpath[256]; assert(strlen(root)+6 < sizeof(linkpath));
    strcpy(linkpath,root); strcat(linkpath,"/link"); assert(symlink("/tmp",linkpath) == 0);
    assert(fs.open(fs.ctx,"link/escape",CB_FS_READ,&h) == CB_FS_INVALID);
    assert(fs.open(fs.ctx,"link",CB_FS_READ,&h) == CB_FS_INVALID);
    assert(fs.lock(fs.ctx,"link",&h) == CB_FS_INVALID);
    count=0; assert(fs.list(fs.ctx,"link",count_files,&count) == CB_FS_INVALID);
    assert(fs.unlink(fs.ctx,"journal/b") == CB_FS_OK);
    assert(fs.rmdir(fs.ctx,"journal") == CB_FS_OK);
    assert(fs.unlink(fs.ctx,"database.lock") == CB_FS_OK);
    cb_posix_fs_destroy(&fs); assert(unlink(linkpath) == 0); assert(rmdir(root) == 0);
    return 0;
}

