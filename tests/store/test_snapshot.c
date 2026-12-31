#define _DARWIN_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#include "snapshot.h"
#include "fs_posix.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
int main(void)
{
    char root[]="/tmp/canban-snapshot-XXXXXX"; assert(mkdtemp(root));
    cb_fs fs; assert(cb_posix_fs_create(root,&fs)==CB_FS_OK);
    assert(fs.mkdir(fs.ctx,"boards")==CB_FS_OK);
    assert(cb_snapshot_write(&fs,"boards","boards/.canban-tmp-0000000000000000000000000000000a","boards/a.json","hello",5)==CB_FS_OK);
    cb_fs_handle h; size_t n; char buf[6]={0};
    assert(fs.open(fs.ctx,"boards/a.json",CB_FS_READ,&h)==CB_FS_OK);
    assert(fs.read(fs.ctx,h,buf,5,&n)==CB_FS_OK && n==5 && !strcmp(buf,"hello"));
    assert(fs.close(fs.ctx,h)==CB_FS_OK);
    assert(cb_snapshot_write(&fs,"boards","boards/.canban-tmp-0000000000000000000000000000000b","boards/a.json","new",3)==CB_FS_OK);
    assert(fs.open(fs.ctx,"boards/a.json",CB_FS_READ,&h)==CB_FS_OK);
    memset(buf,0,sizeof(buf)); assert(fs.read(fs.ctx,h,buf,5,&n)==CB_FS_OK && n==3 && !strcmp(buf,"new"));
    assert(fs.close(fs.ctx,h)==CB_FS_OK);
    assert(cb_snapshot_write(&fs,"boards","bad","boards/a.json","x",1)==CB_FS_INVALID);
    assert(cb_snapshot_remove(&fs,"boards","boards/a.json")==CB_FS_OK);
    assert(cb_snapshot_remove(&fs,"boards","boards/a.json")==CB_FS_OK);
    assert(fs.rmdir(fs.ctx,"boards")==CB_FS_OK);
    cb_posix_fs_destroy(&fs); assert(rmdir(root)==0); return 0;
}
