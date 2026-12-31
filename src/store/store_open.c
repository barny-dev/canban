#include "store_open.h"
#include "snapshot_load.h"
#include "recovery.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct root_entries { unsigned found; int invalid, init_tmp, checkpoint_tmp; } root_entries;
static cb_fs_status check_root(void *ctx,const char *name,cb_fs_entry_type type)
{
    root_entries *r=ctx; unsigned bit=0;
    if (!strcmp(name,"database.lock") && type==CB_FS_FILE) bit=1;
    else if (!strcmp(name,"database.json") && type==CB_FS_FILE) bit=2;
    else if (!strcmp(name,"boards") && type==CB_FS_DIRECTORY) bit=4;
    else if (!strcmp(name,"journal") && type==CB_FS_DIRECTORY) bit=8;
    else if (!strcmp(name,".database.json.init.tmp") && type==CB_FS_FILE) r->init_tmp=1;
    else if (!strcmp(name,".database.json.checkpoint.tmp") && type==CB_FS_FILE) r->checkpoint_tmp=1;
    else r->invalid=1;
    if (r->found & bit) r->invalid=1;
    r->found|=bit; return CB_FS_OK;
}
static cb_store_open_status read_manifest(cb_fs *fs,cb_manifest *out)
{
    cb_fs_handle h; cb_fs_status s=fs->open(fs->ctx,"database.json",CB_FS_READ,&h);
    if (s!=CB_FS_OK) return s==CB_FS_NOT_FOUND?CB_OPEN_CORRUPT:CB_OPEN_IO;
    char data[4097]; size_t used=0; cb_store_open_status result=CB_OPEN_OK;
    while (used<sizeof(data)) {
        size_t n=0; s=fs->read(fs->ctx,h,data+used,sizeof(data)-used,&n);
        if (s!=CB_FS_OK || n>sizeof(data)-used) { result=CB_OPEN_IO; break; }
        if (!n) break;
        used+=n;
    }
    if (fs->close(fs->ctx,h)!=CB_FS_OK && result==CB_OPEN_OK) result=CB_OPEN_IO;
    if (result!=CB_OPEN_OK) return result;
    if (used==sizeof(data)) return CB_OPEN_CORRUPT;
    cb_manifest_status decoded=cb_manifest_decode(data,used,out);
    return decoded==CB_MANIFEST_OK?CB_OPEN_OK:decoded==CB_MANIFEST_UNSUPPORTED?CB_OPEN_UNSUPPORTED:
           decoded==CB_MANIFEST_OUT_OF_MEMORY?CB_OPEN_NO_MEMORY:CB_OPEN_CORRUPT;
}
static cb_reader_status replay(void *ctx,uint64_t seq,const void *payload,size_t size)
{
    (void)seq; cb_state_status s=cb_state_apply_json(ctx,payload,size);
    return s==CB_STATE_VALID?CB_READER_OK:s==CB_STATE_NO_MEMORY?CB_READER_NO_MEMORY:CB_READER_CORRUPT;
}
static cb_store_open_status open_locked(cb_fs *fs,cb_fs_handle lock,cb_store_core **out)
{
    cb_store_open_status result=CB_OPEN_CORRUPT; root_entries root={0};
    cb_state *state=NULL; cb_owned_temps temps={0}; cb_store_core *store=NULL;
    cb_manifest manifest; cb_recovery_result recovered;
    if (fs->list(fs->ctx,"",check_root,&root)!=CB_FS_OK) { result=CB_OPEN_IO; goto fail; }
    if (root.invalid || root.found!=15) goto fail;
    result=read_manifest(fs,&manifest); if (result!=CB_OPEN_OK) goto fail;
    state=cb_state_create(); if (!state) { result=CB_OPEN_NO_MEMORY; goto fail; }
    cb_load_status loaded=cb_snapshot_load(fs,state,&temps);
    if (loaded!=CB_LOAD_OK) { result=loaded==CB_LOAD_NO_MEMORY?CB_OPEN_NO_MEMORY:loaded==CB_LOAD_CORRUPT?CB_OPEN_CORRUPT:CB_OPEN_IO; goto fail; }
    cb_reader_status r=cb_recover_journal(fs,manifest.checkpoint_sequence,replay,state,&recovered);
    if (r!=CB_READER_OK) { result=r==CB_READER_NO_MEMORY?CB_OPEN_NO_MEMORY:r==CB_READER_IO?CB_OPEN_IO:CB_OPEN_CORRUPT; goto fail; }
    cb_state_status valid=cb_state_validate_all(state);
    if (valid!=CB_STATE_VALID) { result=valid==CB_STATE_NO_MEMORY?CB_OPEN_NO_MEMORY:CB_OPEN_CORRUPT; goto fail; }
    loaded=cb_snapshot_clean_temps(fs,&temps);
    if (loaded!=CB_LOAD_OK) { result=CB_OPEN_IO; goto fail; }
    if (root.init_tmp || root.checkpoint_tmp) {
        if (root.init_tmp && fs->unlink(fs->ctx,".database.json.init.tmp")!=CB_FS_OK) { result=CB_OPEN_IO; goto fail; }
        if (root.checkpoint_tmp && fs->unlink(fs->ctx,".database.json.checkpoint.tmp")!=CB_FS_OK) { result=CB_OPEN_IO; goto fail; }
        if (fs->sync_dir(fs->ctx,"")!=CB_FS_OK) { result=CB_OPEN_IO; goto fail; }
    }
    store=calloc(1,sizeof(*store)); if (!store) { result=CB_OPEN_NO_MEMORY; goto fail; }
    char path[40]; (void)snprintf(path,sizeof(path),"journal/%012llu.log",(unsigned long long)recovered.active_segment);
    cb_fs_handle h; if (fs->open(fs->ctx,path,CB_FS_READ_WRITE,&h)!=CB_FS_OK) { result=CB_OPEN_IO; goto fail; }
    if (fs->flush(fs->ctx,h)!=CB_FS_OK || fs->sync_dir(fs->ctx,"journal")!=CB_FS_OK ||
        fs->sync_dir(fs->ctx,"")!=CB_FS_OK) {
        (void)fs->close(fs->ctx,h); result=CB_OPEN_IO; goto fail;
    }
    if (fs->seek(fs->ctx,h,recovered.active_size)!=CB_FS_OK) { (void)fs->close(fs->ctx,h); result=CB_OPEN_IO; goto fail; }
    if (cb_writer_init(&store->writer,fs,h,recovered.active_segment,recovered.last_sequence,recovered.active_size)!=CB_WRITER_OK) {
        (void)fs->close(fs->ctx,h); result=CB_OPEN_CORRUPT; goto fail;
    }
    store->fs=fs; store->lock=lock; store->manifest=manifest; store->state=state;
    store->reclaim_pending=recovered.reclaim_pending;
    cb_owned_temps_free(&temps); *out=store; return CB_OPEN_OK;
fail:
    cb_owned_temps_free(&temps); cb_state_destroy(state); free(store); (void)fs->unlock(fs->ctx,lock); return result;
}
static int supports(cb_fs *fs)
{
    return fs && fs->lock && fs->unlock && fs->list && fs->open && fs->read && fs->write &&
        fs->seek && fs->truncate && fs->flush && fs->close && fs->mkdir && fs->replace &&
        fs->unlink && fs->rmdir && fs->sync_dir;
}
cb_store_open_status cb_store_open_core(cb_fs *fs,cb_store_core **out)
{
    if (out) *out=NULL;
    if (!out || !supports(fs)) return CB_OPEN_INVALID;
    cb_fs_handle lock; cb_fs_status s=fs->lock(fs->ctx,"database.lock",&lock);
    if (s!=CB_FS_OK) return s==CB_FS_BUSY?CB_OPEN_BUSY:CB_OPEN_IO;
    return open_locked(fs,lock,out);
}
cb_store_open_status cb_store_create_core(cb_fs *fs,cb_random_fn random_bytes,void *ctx,cb_store_core **out)
{
    if (out) *out=NULL;
    if (!out || !supports(fs) || !random_bytes) return CB_OPEN_INVALID;
    cb_fs_handle lock; cb_fs_status s=cb_bootstrap_create(fs,random_bytes,ctx,&lock);
    if (s!=CB_FS_OK) return s==CB_FS_BUSY?CB_OPEN_BUSY:s==CB_FS_EXISTS?CB_OPEN_EXISTS:CB_OPEN_IO;
    return open_locked(fs,lock,out);
}
void cb_store_abort(cb_store_core *s)
{
    if (!s) return;
    (void)cb_writer_close(&s->writer); cb_state_destroy(s->state);
    (void)s->fs->unlock(s->fs->ctx,s->lock); free(s);
}
