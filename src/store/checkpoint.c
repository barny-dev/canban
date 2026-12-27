#include "checkpoint.h"
#include "snapshot.h"
#include "canban/journal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int child_of(const char *dir,const char *path)
{
    if (!cb_fs_path_valid(dir,1) || !cb_fs_path_valid(path,0)) return 0;
    size_t n=strlen(dir);
    if (!n) return strchr(path,'/')==NULL;
    return strncmp(dir,path,n)==0 && path[n]=='/' && path[n+1] && !strchr(path+n+1,'/');
}
static cb_fs_status discard(void *ctx,const char *name,cb_fs_entry_type t)
{ (void)ctx; (void)name; (void)t; return CB_FS_OK; }
cb_checkpoint_status cb_checkpoint_run(cb_fs *fs,const cb_manifest *manifest,
    const cb_checkpoint_step *steps,size_t count,const cb_checkpoint_segment *segments,
    size_t segment_count,uint64_t active)
{
    if (!fs || !manifest || (!steps && count) || (!segments && segment_count) ||
        !fs->open || !fs->write || !fs->flush || !fs->close || !fs->replace ||
        !fs->mkdir || !fs->rmdir || !fs->list || !fs->unlink || !fs->sync_dir ||
        !active || active>CB_JOURNAL_MAX_SEGMENT) return CB_CHECKPOINT_INVALID;
    for (size_t i=0;i<count;++i) {
        const cb_checkpoint_step *s=&steps[i];
        if (!s->directory || !s->path || !child_of(s->directory,s->path) ||
            s->action<CB_CHECKPOINT_MKDIR || s->action>CB_CHECKPOINT_RMDIR)
            return CB_CHECKPOINT_INVALID;
        if (s->action==CB_CHECKPOINT_PUT && (!s->temporary ||
            !child_of(s->directory,s->temporary) || !strcmp(s->temporary,s->path) || (!s->data && s->size)))
            return CB_CHECKPOINT_INVALID;
    }
    for (size_t i=0;i<segment_count;++i)
        if (!segments[i].number || segments[i].number>=active ||
            segments[i].last_sequence>manifest->checkpoint_sequence ||
            (i && segments[i-1].number>=segments[i].number)) return CB_CHECKPOINT_INVALID;
    char *data=NULL; size_t length=0;
    if (cb_manifest_encode(manifest,&data,&length)!=CB_MANIFEST_OK) return CB_CHECKPOINT_INVALID;
    for (size_t i=0;i<count;++i) {
        const cb_checkpoint_step *s=&steps[i]; cb_fs_status status=CB_FS_INVALID;
        switch (s->action) {
        case CB_CHECKPOINT_MKDIR:
            status=fs->mkdir(fs->ctx,s->path);
            if (status==CB_FS_EXISTS) status=fs->list(fs->ctx,s->path,discard,NULL);
            if (status==CB_FS_OK) status=fs->sync_dir(fs->ctx,s->directory);
            break;
        case CB_CHECKPOINT_PUT:
            status=cb_snapshot_write(fs,s->directory,s->temporary,s->path,s->data,s->size); break;
        case CB_CHECKPOINT_DELETE:
            status=cb_snapshot_remove(fs,s->directory,s->path); break;
        case CB_CHECKPOINT_RMDIR:
            status=fs->rmdir(fs->ctx,s->path);
            if (status==CB_FS_NOT_FOUND) status=CB_FS_OK;
            if (status==CB_FS_OK) status=fs->sync_dir(fs->ctx,s->directory);
            break;
        }
        if (status!=CB_FS_OK) { free(data); return CB_CHECKPOINT_BEFORE_FRONTIER; }
    }
    cb_fs_status status=cb_snapshot_write(fs,"",".database.json.checkpoint.tmp","database.json",data,length);
    free(data);
    if (status!=CB_FS_OK) return CB_CHECKPOINT_FRONTIER_UNKNOWN;
    for (size_t i=0;i<segment_count;++i) {
        char path[40]; (void)snprintf(path,sizeof(path),"journal/%012llu.log",(unsigned long long)segments[i].number);
        if (cb_snapshot_remove(fs,"journal",path)!=CB_FS_OK) return CB_CHECKPOINT_RECLAIM_FAILED;
    }
    return CB_CHECKPOINT_OK;
}
