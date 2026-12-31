#include "bootstrap.h"
#include "manifest.h"
#include "snapshot.h"
#include "canban/journal.h"
#include <stdlib.h>
#include <string.h>

typedef struct root_check { int unexpected; int lock_seen; } root_check;
static cb_fs_status check_entry(void *ctx, const char *name, cb_fs_entry_type type)
{
    root_check *check=ctx;
    if (!strcmp(name,"database.lock") && type==CB_FS_FILE && !check->lock_seen)
        check->lock_seen=1;
    else check->unexpected=1;
    return CB_FS_OK;
}
static cb_fs_status write_all(cb_fs *fs, cb_fs_handle h, const unsigned char *p, size_t n)
{
    while (n) {
        size_t count=0; cb_fs_status s=fs->write(fs->ctx,h,p,n,&count);
        if (s!=CB_FS_OK) return s;
        if (!count || count>n) return CB_FS_IO;
        p+=count; n-=count;
    }
    return CB_FS_OK;
}
cb_fs_status cb_bootstrap_create(cb_fs *fs, cb_random_fn random_bytes, void *random_ctx,
                                  cb_fs_handle *lock_out)
{
    if (lock_out) *lock_out=-1;
    if (!fs || !random_bytes || !lock_out || !fs->lock || !fs->unlock || !fs->list ||
        !fs->mkdir || !fs->open || !fs->write || !fs->flush || !fs->close ||
        !fs->sync_dir || !fs->replace || !fs->unlink) return CB_FS_INVALID;
    cb_fs_handle lock=-1; cb_fs_status s=fs->lock(fs->ctx,"database.lock",&lock);
    if (s!=CB_FS_OK) return s;
    root_check check={0};
    s=fs->list(fs->ctx,"",check_entry,&check);
    if (s!=CB_FS_OK) goto fail;
    if (check.unexpected || !check.lock_seen) { s=CB_FS_EXISTS; goto fail; }
    unsigned char bytes[16];
    s=random_bytes(random_ctx,bytes,sizeof(bytes));
    if (s!=CB_FS_OK) goto fail;
    static const char hex[]="0123456789abcdef";
    cb_manifest m={{0},0};
    for (size_t i=0;i<sizeof(bytes);++i) { m.database_id[2*i]=hex[bytes[i]>>4]; m.database_id[2*i+1]=hex[bytes[i]&15]; }
    char *manifest=NULL; size_t manifest_size=0;
    cb_manifest_status ms=cb_manifest_encode(&m,&manifest,&manifest_size);
    if (ms!=CB_MANIFEST_OK) { s=CB_FS_IO; goto fail; }
    s=fs->sync_dir(fs->ctx,"");
    if (s!=CB_FS_OK) goto free_manifest;
    s=fs->mkdir(fs->ctx,"journal");
    if (s!=CB_FS_OK) goto free_manifest;
    s=fs->mkdir(fs->ctx,"boards");
    if (s!=CB_FS_OK) goto free_manifest;
    s=fs->sync_dir(fs->ctx,"");
    if (s!=CB_FS_OK) goto free_manifest;
    cb_fs_handle file;
    s=fs->open(fs->ctx,"journal/000000000001.log",CB_FS_CREATE_EXCLUSIVE,&file);
    if (s!=CB_FS_OK) goto free_manifest;
    unsigned char header[CB_JOURNAL_HEADER_SIZE];
    if (cb_journal_header_encode(header,1,1)!=CB_JOURNAL_OK) s=CB_FS_IO;
    else s=write_all(fs,file,header,sizeof(header));
    if (s==CB_FS_OK) s=fs->flush(fs->ctx,file);
    cb_fs_status closed=fs->close(fs->ctx,file);
    if (s==CB_FS_OK) s=closed;
    if (s!=CB_FS_OK) goto free_manifest;
    s=fs->sync_dir(fs->ctx,"journal");
    if (s!=CB_FS_OK) goto free_manifest;
    s=cb_snapshot_write(fs,"",".database.json.init.tmp","database.json",manifest,manifest_size);
    if (s!=CB_FS_OK) goto free_manifest;
    free(manifest); *lock_out=lock; return CB_FS_OK;
free_manifest:
    free(manifest);
fail:
    (void)fs->unlock(fs->ctx,lock);
    return s;
}
