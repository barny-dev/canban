#include "sim_fs.h"
#include <stdlib.h>
#include <string.h>
#define MAX_ENTRIES 64
#define MAX_HANDLES 64
#define MAX_PATH 160
#define MAX_BYTES 65536

typedef struct node {
    int used, directory, locked;
    unsigned char data[MAX_BYTES], durable[MAX_BYTES];
    size_t size, durable_size;
} node;
typedef struct entry { int used, inode; char path[MAX_PATH]; } entry;
typedef struct handle { int used, inode, lock; size_t offset; } handle;
struct cb_sim_fs {
    cb_fs fs;
    node nodes[MAX_ENTRIES];
    entry live[MAX_ENTRIES], durable[MAX_ENTRIES];
    handle handles[MAX_HANDLES];
    size_t calls, failure, max_write, max_read, capacity_faults;
    unsigned generation;
    int fail_flush_after_effect, fail_write_after_effect;
    int interrupt_at_fault;
    struct cb_sim_fs *crash_image;
};
static int fail(cb_sim_fs *s)
{
    ++s->calls;
    if (s->failure && s->calls==s->failure) {
        if (s->interrupt_at_fault) {
            s->crash_image=malloc(sizeof(*s));
            if (!s->crash_image) abort();
            memcpy(s->crash_image,s,sizeof(*s));
            s->crash_image->crash_image=NULL;
        }
        s->failure=0; return 1;
    }
    return 0;
}
static int find(const entry *entries,const char *path)
{ for (int i=0;i<MAX_ENTRIES;++i) if (entries[i].used && !strcmp(entries[i].path,path)) return i; return -1; }
static int unused_entry(entry *entries)
{ for (int i=0;i<MAX_ENTRIES;++i) if (!entries[i].used) return i; return -1; }
static int new_inode(cb_sim_fs *s,int directory)
{
    for (int i=1;i<MAX_ENTRIES;++i) if (!s->nodes[i].used) {
        s->nodes[i].used=1; s->nodes[i].directory=directory; return i;
    }
    return -1;
}
static int parent_of(const char *path,char *parent)
{
    size_t n=strlen(path); if (n>=MAX_PATH) return 0;
    memcpy(parent,path,n+1); char *slash=strrchr(parent,'/');
    if (slash) *slash='\0'; else parent[0]='\0';
    return 1;
}
static int parent_exists(cb_sim_fs *s,const char *path)
{
    char parent[MAX_PATH]; if (!parent_of(path,parent)) return 0;
    while (*parent) {
        int i=find(s->live,parent);
        if (i<0 || !s->nodes[s->live[i].inode].directory) return 0;
        char *slash=strrchr(parent,'/');
        if (slash) *slash='\0'; else parent[0]='\0';
    }
    return 1;
}
static int child_of(const char *dir,const char *path)
{
    char parent[MAX_PATH]; return parent_of(path,parent) && !strcmp(dir,parent);
}
static handle *get_handle(cb_sim_fs *s,cb_fs_handle h)
{
    if (h<=0) return NULL;
    size_t value=(size_t)h-1;
    if (value/MAX_HANDLES!=s->generation) return NULL;
    size_t i=value%MAX_HANDLES;
    return s->handles[i].used ? &s->handles[i] : NULL;
}
static cb_fs_status new_handle(cb_sim_fs *s,int inode,int lock,cb_fs_handle *out)
{
    for (int i=0;i<MAX_HANDLES;++i) if (!s->handles[i].used) {
        s->handles[i]=(handle){1,inode,lock,0}; *out=(cb_fs_handle)((size_t)s->generation*MAX_HANDLES+(size_t)i+1); return CB_FS_OK;
    }
    return CB_FS_IO;
}
static cb_fs_status sim_open(void *v,const char *path,cb_fs_open_mode mode,cb_fs_handle *out)
{
    cb_sim_fs *s=v; if (out) *out=-1;
    if (!out || !cb_fs_path_valid(path,0) || strlen(path)>=MAX_PATH || mode>CB_FS_CREATE_EXCLUSIVE) return CB_FS_INVALID;
    if (fail(s)) return CB_FS_IO;
    int i=find(s->live,path);
    if (!parent_exists(s,path)) return CB_FS_NOT_FOUND;
    if (i>=0 && mode==CB_FS_CREATE_EXCLUSIVE) return CB_FS_EXISTS;
    if (i<0 && mode!=CB_FS_CREATE_EXCLUSIVE) return CB_FS_NOT_FOUND;
    if (i<0) {
        if (!parent_exists(s,path)) return CB_FS_NOT_FOUND;
        int e=unused_entry(s->live), inode=new_inode(s,0);
        if (e<0 || inode<0) return CB_FS_IO;
        s->live[e].used=1; s->live[e].inode=inode; memcpy(s->live[e].path,path,strlen(path)+1); i=e;
    }
    if (s->nodes[s->live[i].inode].directory) return CB_FS_INVALID;
    return new_handle(s,s->live[i].inode,0,out);
}
static cb_fs_status sim_read(void *v,cb_fs_handle h,void *buf,size_t size,size_t *out)
{
    cb_sim_fs *s=v; if (out) *out=0; handle *p=get_handle(s,h);
    if (!p || !out || (!buf && size)) return CB_FS_INVALID;
    if (fail(s)) return CB_FS_IO;
    node *n=&s->nodes[p->inode]; size_t available=p->offset<n->size?n->size-p->offset:0;
    if (size>available) size=available;
    if (s->max_read && size>s->max_read) size=s->max_read;
    if (size) memcpy(buf,n->data+p->offset,size);
    p->offset+=size; *out=size; return CB_FS_OK;
}
static cb_fs_status sim_write(void *v,cb_fs_handle h,const void *buf,size_t size,size_t *out)
{
    cb_sim_fs *s=v; if (out) *out=0; handle *p=get_handle(s,h);
    if (!p || !out || (!buf && size)) return CB_FS_INVALID;
    if (fail(s)) return CB_FS_IO;
    if (s->max_write && size>s->max_write) size=s->max_write;
    if (p->offset>MAX_BYTES || size>MAX_BYTES-p->offset) { ++s->capacity_faults; return CB_FS_IO; }
    node *n=&s->nodes[p->inode];
    if (p->offset>n->size) memset(n->data+n->size,0,p->offset-n->size);
    if (size) memcpy(n->data+p->offset,buf,size);
    p->offset+=size; if (p->offset>n->size) n->size=p->offset;
    *out=size;
    if (s->fail_write_after_effect) { s->fail_write_after_effect=0; return CB_FS_IO; }
    return CB_FS_OK;
}
static cb_fs_status sim_seek(void *v,cb_fs_handle h,uint64_t offset)
{
    cb_sim_fs *s=v; handle *p=get_handle(s,h);
    if (!p || offset>MAX_BYTES) return CB_FS_INVALID;
    if (fail(s)) return CB_FS_IO;
    p->offset=(size_t)offset; return CB_FS_OK;
}
static cb_fs_status sim_truncate(void *v,cb_fs_handle h,uint64_t size)
{
    cb_sim_fs *s=v; handle *p=get_handle(s,h);
    if (!p || size>MAX_BYTES) return CB_FS_INVALID;
    if (fail(s)) return CB_FS_IO;
    node *n=&s->nodes[p->inode]; if (size>n->size) memset(n->data+n->size,0,(size_t)size-n->size);
    n->size=(size_t)size; return CB_FS_OK;
}
static cb_fs_status sim_flush(void *v,cb_fs_handle h)
{
    cb_sim_fs *s=v; handle *p=get_handle(s,h); if (!p) return CB_FS_INVALID;
    if (fail(s)) return CB_FS_IO;
    node *n=&s->nodes[p->inode]; memcpy(n->durable,n->data,n->size); n->durable_size=n->size;
    if (s->fail_flush_after_effect) { s->fail_flush_after_effect=0; return CB_FS_IO; }
    return CB_FS_OK;
}
static cb_fs_status sim_close(void *v,cb_fs_handle h)
{
    cb_sim_fs *s=v; handle *p=get_handle(s,h); if (!p) return CB_FS_INVALID;
    int failed=fail(s);
    if (p->lock) s->nodes[p->inode].locked=0;
    p->used=0; return failed ? CB_FS_IO : CB_FS_OK;
}
static cb_fs_status sim_mkdir(void *v,const char *path)
{
    cb_sim_fs *s=v;
    if (!cb_fs_path_valid(path,0) || strlen(path)>=MAX_PATH) return CB_FS_INVALID;
    if (fail(s)) return CB_FS_IO;
    if (find(s->live,path)>=0) return CB_FS_EXISTS;
    if (!parent_exists(s,path)) return CB_FS_NOT_FOUND;
    int e=unused_entry(s->live), inode=new_inode(s,1);
    if (e<0 || inode<0) return CB_FS_IO;
    s->live[e].used=1; s->live[e].inode=inode; memcpy(s->live[e].path,path,strlen(path)+1); return CB_FS_OK;
}
static int valid_directory(cb_sim_fs *s,const char *path)
{
    if (!cb_fs_path_valid(path,1)) return 0;
    if (!*path) return 1;
    int i=find(s->live,path); return i>=0 && parent_exists(s,path) && s->nodes[s->live[i].inode].directory;
}
static cb_fs_status sim_list(void *v,const char *path,cb_fs_visit_fn visit,void *ctx)
{
    cb_sim_fs *s=v;
    if (!visit || !valid_directory(s,path)) return CB_FS_INVALID;
    if (fail(s)) return CB_FS_IO;
    for (int i=0;i<MAX_ENTRIES;++i) if (s->live[i].used && child_of(path,s->live[i].path)) {
        const char *name=strrchr(s->live[i].path,'/'); name=name?name+1:s->live[i].path;
        cb_fs_status st=visit(ctx,name,s->nodes[s->live[i].inode].directory?CB_FS_DIRECTORY:CB_FS_FILE);
        if (st!=CB_FS_OK) return st;
    }
    return CB_FS_OK;
}
static cb_fs_status sim_sync_dir(void *v,const char *path)
{
    cb_sim_fs *s=v; if (!valid_directory(s,path)) return CB_FS_INVALID;
    if (fail(s)) return CB_FS_IO;
    for (int i=0;i<MAX_ENTRIES;++i) if (s->durable[i].used && child_of(path,s->durable[i].path)) s->durable[i].used=0;
    for (int i=0;i<MAX_ENTRIES;++i) if (s->live[i].used && child_of(path,s->live[i].path)) {
        int e=unused_entry(s->durable); if (e<0) return CB_FS_IO; s->durable[e]=s->live[i];
    }
    return CB_FS_OK;
}
static cb_fs_status sim_replace(void *v,const char *from,const char *to)
{
    cb_sim_fs *s=v; char a[MAX_PATH],b[MAX_PATH];
    if (!cb_fs_path_valid(from,0) || !cb_fs_path_valid(to,0) || !parent_of(from,a) || !parent_of(to,b) || strcmp(a,b)) return CB_FS_INVALID;
    if (fail(s)) return CB_FS_IO;
    int f=find(s->live,from), t=find(s->live,to);
    if (f<0) return CB_FS_NOT_FOUND;
    if (s->nodes[s->live[f].inode].directory || (t>=0 && s->nodes[s->live[t].inode].directory)) return CB_FS_INVALID;
    if (f==t) return CB_FS_OK;
    if (t>=0) s->live[t].used=0;
    memcpy(s->live[f].path,to,strlen(to)+1); return CB_FS_OK;
}
static cb_fs_status remove_entry(cb_sim_fs *s,const char *path,int directory)
{
    if (!cb_fs_path_valid(path,0)) return CB_FS_INVALID;
    if (fail(s)) return CB_FS_IO;
    int i=find(s->live,path); if (i<0) return CB_FS_NOT_FOUND;
    if (s->nodes[s->live[i].inode].directory!=directory) return CB_FS_INVALID;
    if (directory) for (int j=0;j<MAX_ENTRIES;++j)
        if (s->live[j].used && child_of(path,s->live[j].path)) return CB_FS_IO;
    s->live[i].used=0; return CB_FS_OK;
}
static cb_fs_status sim_unlink(void *v,const char *p) { return remove_entry(v,p,0); }
static cb_fs_status sim_rmdir(void *v,const char *p) { return remove_entry(v,p,1); }
static cb_fs_status sim_lock(void *v,const char *path,cb_fs_handle *out)
{
    cb_sim_fs *s=v; if (out) *out=-1;
    if (!out || !cb_fs_path_valid(path,0) || strlen(path)>=MAX_PATH) return CB_FS_INVALID;
    if (fail(s)) return CB_FS_IO;
    int i=find(s->live,path);
    if (i<0) {
        if (!parent_exists(s,path)) return CB_FS_NOT_FOUND;
        int e=unused_entry(s->live), inode=new_inode(s,0); if (e<0 || inode<0) return CB_FS_IO;
        s->live[e].used=1; s->live[e].inode=inode; memcpy(s->live[e].path,path,strlen(path)+1); i=e;
    }
    int inode=s->live[i].inode;
    if (s->nodes[inode].directory) return CB_FS_INVALID;
    if (s->nodes[inode].locked) return CB_FS_BUSY;
    cb_fs_status st=new_handle(s,inode,1,out); if (st==CB_FS_OK) s->nodes[inode].locked=1; return st;
}
static cb_fs_status sim_unlock(void *v,cb_fs_handle h)
{ cb_sim_fs *s=v; handle *p=get_handle(s,h); if (!p || !p->lock) return CB_FS_INVALID; return sim_close(v,h); }
cb_sim_fs *cb_sim_fs_create(void)
{
    cb_sim_fs *s=calloc(1,sizeof(*s)); if (!s) return NULL;
    s->nodes[0].used=1; s->nodes[0].directory=1;
    s->fs=(cb_fs){s,sim_open,sim_read,sim_write,sim_seek,sim_truncate,sim_flush,sim_close,sim_mkdir,sim_list,sim_sync_dir,sim_replace,sim_unlink,sim_rmdir,sim_lock,sim_unlock}; return s;
}
void cb_sim_fs_destroy(cb_sim_fs *s) { if (s) free(s->crash_image); free(s); }
cb_fs *cb_sim_fs_interface(cb_sim_fs *s) { return s ? &s->fs : NULL; }
void cb_sim_fs_crash(cb_sim_fs *s)
{
    if (!s) return;
    if (s->crash_image) {
        cb_sim_fs *image=s->crash_image;
        memcpy(s,image,sizeof(*s)); free(image);
    }
    memcpy(s->live,s->durable,sizeof(s->live)); memset(s->handles,0,sizeof(s->handles));
    ++s->generation;
    for (int i=0;i<MAX_ENTRIES;++i) if (s->nodes[i].used) {
        node *n=&s->nodes[i]; memcpy(n->data,n->durable,n->durable_size);
        n->size=n->durable_size; n->locked=0;
    }
    s->failure=0; s->calls=0; s->fail_flush_after_effect=0; s->fail_write_after_effect=0; s->interrupt_at_fault=0;
}
void cb_sim_fs_fail_after(cb_sim_fs *s,size_t n) { if (s) { s->calls=0; s->failure=n; } }
void cb_sim_fs_short_writes(cb_sim_fs *s,size_t n) { if (s) s->max_write=n; }
void cb_sim_fs_short_reads(cb_sim_fs *s,size_t n) { if (s) s->max_read=n; }
void cb_sim_fs_fail_next_flush_after_effect(cb_sim_fs *s) { if (s) s->fail_flush_after_effect=1; }
void cb_sim_fs_fail_next_write_after_effect(cb_sim_fs *s) { if (s) s->fail_write_after_effect=1; }
size_t cb_sim_fs_calls(const cb_sim_fs *s) { return s ? s->calls : 0; }
int cb_sim_fs_fault_pending(const cb_sim_fs *s) { return s && s->failure != 0; }
size_t cb_sim_fs_capacity_faults(const cb_sim_fs *s) { return s?s->capacity_faults:0; }
int cb_sim_fs_after_effect_pending(const cb_sim_fs *s) { return s && (s->fail_write_after_effect || s->fail_flush_after_effect); }
void cb_sim_fs_interrupt_at_fault(cb_sim_fs *s) { if (s) s->interrupt_at_fault=1; }
cb_fs_status cb_sim_fs_persist_prefix(cb_sim_fs *s,const char *path,size_t length)
{
    if (!s || !path) return CB_FS_INVALID;
    int i=find(s->live,path); if (i<0) return CB_FS_NOT_FOUND;
    node *n=&s->nodes[s->live[i].inode];
    if (n->directory || length<n->durable_size || length>n->size) return CB_FS_INVALID;
    memcpy(n->durable+n->durable_size,n->data+n->durable_size,length-n->durable_size);
    n->durable_size=length; return CB_FS_OK;
}

