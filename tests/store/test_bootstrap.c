#define _DARWIN_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#include "bootstrap.h"
#include "manifest.h"
#include "canban/journal.h"
#include "fs_posix.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static cb_fs_status random_id(void *ctx,unsigned char *out,size_t n)
{ (void)ctx; for (size_t i=0;i<n;++i) out[i]=(unsigned char)i; return CB_FS_OK; }
int main(void)
{
    char root[]="/tmp/canban-bootstrap-XXXXXX"; assert(mkdtemp(root));
    cb_fs fs; assert(cb_posix_fs_create(root,&fs)==CB_FS_OK);
    cb_fs_handle lock,second,h;
    assert(cb_bootstrap_create(&fs,random_id,NULL,&lock)==CB_FS_OK);
    assert(cb_bootstrap_create(&fs,random_id,NULL,&second)==CB_FS_BUSY);
    assert(fs.open(fs.ctx,"database.json",CB_FS_READ,&h)==CB_FS_OK);
    char buf[512]; size_t n; assert(fs.read(fs.ctx,h,buf,sizeof(buf),&n)==CB_FS_OK);
    cb_manifest m; assert(cb_manifest_decode(buf,n,&m)==CB_MANIFEST_OK);
    assert(!strcmp(m.database_id,"000102030405060708090a0b0c0d0e0f") && m.checkpoint_sequence==0);
    assert(fs.close(fs.ctx,h)==CB_FS_OK);
    assert(fs.open(fs.ctx,"journal/000000000001.log",CB_FS_READ,&h)==CB_FS_OK);
    unsigned char header[CB_JOURNAL_HEADER_SIZE]; uint64_t seg,seq;
    assert(fs.read(fs.ctx,h,header,sizeof(header),&n)==CB_FS_OK && n==sizeof(header));
    assert(cb_journal_header_decode(header,n,&seg,&seq)==CB_JOURNAL_OK && seg==1 && seq==1);
    assert(fs.close(fs.ctx,h)==CB_FS_OK);
    assert(fs.unlock(fs.ctx,lock)==CB_FS_OK);
    assert(cb_bootstrap_create(&fs,random_id,NULL,&second)==CB_FS_EXISTS);
    assert(fs.unlink(fs.ctx,"database.json")==CB_FS_OK);
    assert(fs.unlink(fs.ctx,"journal/000000000001.log")==CB_FS_OK);
    assert(fs.rmdir(fs.ctx,"journal")==CB_FS_OK);
    assert(fs.rmdir(fs.ctx,"boards")==CB_FS_OK);
    assert(fs.unlink(fs.ctx,"database.lock")==CB_FS_OK);
    cb_posix_fs_destroy(&fs); assert(rmdir(root)==0);
    return 0;
}
