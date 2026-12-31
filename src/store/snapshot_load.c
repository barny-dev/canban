#include "snapshot_load.h"
#include "canban/journal.h"
#include "validation.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct loader { cb_fs *fs; cb_state *state; cb_owned_temps *temps; cb_load_status status; char board[33]; } loader;
int cb_snapshot_account_raw(uint64_t *total,size_t chunk_size)
{
    const uint64_t limit=((uint64_t)CB_JOURNAL_MAX_PAYLOAD+1u)*1024u;
    if (!total || *total>limit || (uint64_t)chunk_size>limit-*total) return 0;
    *total+=(uint64_t)chunk_size; return 1;
}
static int temp_name(const char *name)
{
    const char prefix[]=".canban-tmp-"; size_t n=sizeof(prefix)-1;
    return strlen(name)==n+32 && !memcmp(name,prefix,n) && cb_valid_id(name+n,32);
}
static cb_load_status add_temp(cb_owned_temps *t,const char *path)
{
    if (t->len==t->capacity) {
        if (t->capacity>SIZE_MAX/2/sizeof(*t->paths)) return CB_LOAD_NO_MEMORY;
        size_t cap=t->capacity?t->capacity*2:8; char **p=realloc(t->paths,cap*sizeof(*p));
        if (!p) return CB_LOAD_NO_MEMORY;
        t->paths=p; t->capacity=cap;
    }
    size_t n=strlen(path); char *copy=malloc(n+1); if (!copy) return CB_LOAD_NO_MEMORY;
    memcpy(copy,path,n+1); t->paths[t->len++]=copy; return CB_LOAD_OK;
}
static cb_load_status read_image(loader *l,const char *path,int card,const char *id)
{
    cb_fs_handle h; cb_fs_status fs_status=l->fs->open(l->fs->ctx,path,CB_FS_READ,&h);
    if (fs_status!=CB_FS_OK) return fs_status==CB_FS_NOT_FOUND?CB_LOAD_CORRUPT:CB_LOAD_IO;
    char chunk[4096],*bytes=NULL; size_t len=0,cap=0,significant=0;
    const size_t limit=(size_t)CB_JOURNAL_MAX_PAYLOAD*2u+1u;
    uint64_t raw=0; int in_string=0,escaped=0,pending=0; cb_load_status result=CB_LOAD_OK;
    for (;;) {
        size_t n=0; fs_status=l->fs->read(l->fs->ctx,h,chunk,sizeof(chunk),&n);
        if (fs_status!=CB_FS_OK || n>sizeof(chunk)) { result=CB_LOAD_IO; break; }
        if (!n) break;
        if (!cb_snapshot_account_raw(&raw,n)) { result=CB_LOAD_CORRUPT; break; }
        for (size_t i=0;i<n;++i) {
            unsigned char c=(unsigned char)chunk[i];
            if (!in_string && (c==' ' || c=='\t' || c=='\r' || c=='\n')) { pending=1; continue; }
            if (significant==CB_JOURNAL_MAX_PAYLOAD) { result=CB_LOAD_CORRUPT; break; }
            ++significant;
            size_t needed=len+1u+(size_t)pending;
            if (needed>limit) { result=CB_LOAD_CORRUPT; break; }
            if (needed>cap) {
                size_t next=cap?cap:4096;
                while (next<needed) { if (next>limit/2) { next=limit; break; } next*=2; }
                char *p=realloc(bytes,next); if (!p) { result=CB_LOAD_NO_MEMORY; break; }
                bytes=p; cap=next;
            }
            if (pending) { bytes[len++]=' '; pending=0; }
            bytes[len++]=(char)c;
            if (in_string) {
                if (escaped) escaped=0;
                else if (c=='\\') escaped=1;
                else if (c=='"') in_string=0;
            } else if (c=='"') in_string=1;
        }
        if (result!=CB_LOAD_OK) break;
    }
    if (result==CB_LOAD_OK && pending) {
        if (len==limit) result=CB_LOAD_CORRUPT;
        else {
            if (len==cap) {
                char *p=realloc(bytes,len+1);
                if (!p) result=CB_LOAD_NO_MEMORY;
                else { bytes=p; cap=len+1; }
            }
            if (result==CB_LOAD_OK) bytes[len++]=' ';
        }
    }
    if (l->fs->close(l->fs->ctx,h)!=CB_FS_OK && result==CB_LOAD_OK) result=CB_LOAD_IO;
    if (result==CB_LOAD_OK) {
        yyjson_read_err error={0};
        yyjson_doc *doc=bytes?yyjson_read_opts(bytes,len,0,NULL,&error):NULL;
        if (!doc) result=error.code==YYJSON_READ_ERROR_MEMORY_ALLOCATION?CB_LOAD_NO_MEMORY:CB_LOAD_CORRUPT;
        else {
            cb_state_status s=cb_state_insert_snapshot(l->state,card,l->board,card?id:NULL,yyjson_doc_get_root(doc));
            if (s!=CB_STATE_VALID) result=s==CB_STATE_NO_MEMORY?CB_LOAD_NO_MEMORY:CB_LOAD_CORRUPT;
            yyjson_doc_free(doc);
        }
    }
    free(bytes); return result;
}
static cb_fs_status cards_entry(void *ctx,const char *name,cb_fs_entry_type type)
{
    loader *l=ctx; char path[160];
    int n=snprintf(path,sizeof(path),"boards/%s/cards/%s",l->board,name);
    if (n<0 || (size_t)n>=sizeof(path) || type!=CB_FS_FILE) { l->status=CB_LOAD_CORRUPT; return CB_FS_IO; }
    if (temp_name(name)) l->status=add_temp(l->temps,path);
    else if (strlen(name)==37 && !strcmp(name+32,".json") && cb_valid_id(name,32)) {
        char id[33]; memcpy(id,name,32); id[32]='\0'; l->status=read_image(l,path,1,id);
    } else l->status=CB_LOAD_CORRUPT;
    return l->status==CB_LOAD_OK?CB_FS_OK:CB_FS_IO;
}
static cb_fs_status board_entry(void *ctx,const char *name,cb_fs_entry_type type)
{
    loader *l=ctx; char path[160];
    int n=snprintf(path,sizeof(path),"boards/%s/%s",l->board,name);
    if (n<0 || (size_t)n>=sizeof(path)) { l->status=CB_LOAD_CORRUPT; return CB_FS_IO; }
    if (type==CB_FS_FILE && !strcmp(name,"board.json")) l->status=read_image(l,path,0,NULL);
    else if (type==CB_FS_DIRECTORY && !strcmp(name,"cards")) {
        cb_fs_status s=l->fs->list(l->fs->ctx,path,cards_entry,l);
        if (s!=CB_FS_OK && l->status==CB_LOAD_OK) l->status=CB_LOAD_IO;
    } else if (type==CB_FS_FILE && temp_name(name)) l->status=add_temp(l->temps,path);
    else l->status=CB_LOAD_CORRUPT;
    return l->status==CB_LOAD_OK?CB_FS_OK:CB_FS_IO;
}
static cb_fs_status boards_entry(void *ctx,const char *name,cb_fs_entry_type type)
{
    loader *l=ctx;
    if (type!=CB_FS_DIRECTORY || !cb_valid_id(name,strlen(name))) { l->status=CB_LOAD_CORRUPT; return CB_FS_IO; }
    memcpy(l->board,name,33); char path[48]; (void)snprintf(path,sizeof(path),"boards/%s",name);
    cb_fs_status s=l->fs->list(l->fs->ctx,path,board_entry,l);
    if (s!=CB_FS_OK && l->status==CB_LOAD_OK) l->status=CB_LOAD_IO;
    return l->status==CB_LOAD_OK?CB_FS_OK:CB_FS_IO;
}
cb_load_status cb_snapshot_load(cb_fs *fs,cb_state *state,cb_owned_temps *temps)
{
    if (temps) memset(temps,0,sizeof(*temps));
    if (!fs || !fs->list || !fs->open || !fs->read || !fs->close || !state || !temps) return CB_LOAD_IO;
    loader l={fs,state,temps,CB_LOAD_OK,{0}};
    if (fs->list(fs->ctx,"boards",boards_entry,&l)!=CB_FS_OK && l.status==CB_LOAD_OK) l.status=CB_LOAD_IO;
    return l.status;
}
cb_load_status cb_snapshot_clean_temps(cb_fs *fs,const cb_owned_temps *temps)
{
    if (!fs || !fs->unlink || !fs->sync_dir || !temps) return CB_LOAD_IO;
    for (size_t i=0;i<temps->len;++i) {
        const char *path=temps->paths[i],*slash=strrchr(path,'/');
        if (!slash || (size_t)(slash-path)>=160) return CB_LOAD_CORRUPT;
        char dir[160]; size_t n=(size_t)(slash-path); memcpy(dir,path,n); dir[n]='\0';
        if (!temp_name(slash+1)) return CB_LOAD_CORRUPT;
        cb_fs_status s=fs->unlink(fs->ctx,path);
        if (s!=CB_FS_OK && s!=CB_FS_NOT_FOUND) return CB_LOAD_IO;
        if (fs->sync_dir(fs->ctx,dir)!=CB_FS_OK) return CB_LOAD_IO;
    }
    return CB_LOAD_OK;
}
void cb_owned_temps_free(cb_owned_temps *t)
{ if (t) { for (size_t i=0;i<t->len;++i) free(t->paths[i]); free(t->paths); memset(t,0,sizeof(*t)); } }
