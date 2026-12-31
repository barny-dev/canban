#include "store_internal.h"
#include "checkpoint.h"
#include "snapshot_load.h"
#include "snapshot.h"
#include "journal_reader.h"
#include "canban/journal.h"
#include "validation.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef CB_CHECKPOINT_TRANSACTION_LIMIT
#define CB_CHECKPOINT_TRANSACTION_LIMIT 100u
#endif
#ifndef CB_CHECKPOINT_DELAY_SECONDS
#define CB_CHECKPOINT_DELAY_SECONDS 60u
#endif
#if CB_CHECKPOINT_TRANSACTION_LIMIT < 1 || CB_CHECKPOINT_DELAY_SECONDS < 1
#error "checkpoint thresholds must be positive"
#endif

typedef struct disk_board { char id[33]; int board_file,cards_dir; } disk_board;
typedef struct disk_card { char board[33],id[33]; } disk_card;
typedef struct disk_state {
    cb_fs *fs; disk_board *boards; size_t bn,bc; disk_card *cards; size_t cn,cc;
    char current[33]; cb_status status;
} disk_state;
typedef struct step_list { cb_checkpoint_step *v; size_t n,cap; } step_list;
typedef struct segment_list { cb_checkpoint_segment *v; size_t n,cap; cb_fs *fs; uint64_t active; cb_status status; } segment_list;
static int grow(void **buffer,size_t *capacity,size_t count,size_t item_size)
{
    if (count<*capacity) return 1;
    if (*capacity>SIZE_MAX/2/item_size) return 0;
    size_t next=*capacity?*capacity*2:8; void *p=realloc(*buffer,next*item_size);
    if (!p) return 0;
    *buffer=p; *capacity=next; return 1;
}
static int valid_temp(const char *s)
{ const char *p=".canban-tmp-"; size_t n=strlen(p); return strlen(s)==n+32 && !memcmp(s,p,n) && cb_valid_id(s+n,32); }
static cb_fs_status disk_card_entry(void *ctx,const char *name,cb_fs_entry_type type)
{
    disk_state *d=ctx;
    if (type!=CB_FS_FILE) { d->status=CB_CORRUPT; return CB_FS_IO; }
    if (valid_temp(name)) return CB_FS_OK;
    if (strlen(name)!=37 || strcmp(name+32,".json") || !cb_valid_id(name,32)) { d->status=CB_CORRUPT; return CB_FS_IO; }
    if (!grow((void **)&d->cards,&d->cc,d->cn,sizeof(*d->cards))) { d->status=CB_INTERNAL; return CB_FS_IO; }
    disk_card *c=&d->cards[d->cn++]; memcpy(c->board,d->current,33); memcpy(c->id,name,32); c->id[32]=0; return CB_FS_OK;
}
static cb_fs_status disk_board_entry(void *ctx,const char *name,cb_fs_entry_type type)
{
    disk_state *d=ctx; disk_board *b=&d->boards[d->bn-1];
    if (type==CB_FS_FILE && !strcmp(name,"board.json")) { b->board_file=1; return CB_FS_OK; }
    if (type==CB_FS_FILE && valid_temp(name)) return CB_FS_OK;
    if (type==CB_FS_DIRECTORY && !strcmp(name,"cards")) {
        b->cards_dir=1; char path[80]; (void)snprintf(path,sizeof(path),"boards/%s/cards",d->current);
        cb_fs_status s=d->fs->list(d->fs->ctx,path,disk_card_entry,d);
        if (s!=CB_FS_OK && d->status==CB_OK) d->status=CB_IO_ERROR;
        return s;
    }
    d->status=CB_CORRUPT; return CB_FS_IO;
}
static cb_fs_status disk_board_visit(void *ctx,const char *name,cb_fs_entry_type type)
{
    disk_state *d=ctx;
    if (type!=CB_FS_DIRECTORY || !cb_valid_id(name,strlen(name))) { d->status=CB_CORRUPT; return CB_FS_IO; }
    if (!grow((void **)&d->boards,&d->bc,d->bn,sizeof(*d->boards))) { d->status=CB_INTERNAL; return CB_FS_IO; }
    disk_board *b=&d->boards[d->bn++]; memset(b,0,sizeof(*b)); memcpy(b->id,name,33); memcpy(d->current,name,33);
    char path[48]; (void)snprintf(path,sizeof(path),"boards/%s",name);
    cb_fs_status s=d->fs->list(d->fs->ctx,path,disk_board_entry,d);
    if (s!=CB_FS_OK && d->status==CB_OK) d->status=CB_IO_ERROR;
    return s;
}
static int segment_cmp(const void *a,const void *b)
{ const cb_checkpoint_segment *x=a,*y=b; return (x->number>y->number)-(x->number<y->number); }
static cb_reader_status ignore_record(void *ctx,uint64_t seq,const void *data,size_t size)
{ (void)ctx; (void)seq; (void)data; (void)size; return CB_READER_OK; }
static cb_fs_status segment_entry(void *ctx,const char *name,cb_fs_entry_type type)
{
    segment_list *s=ctx; uint64_t number=0;
    if (type!=CB_FS_FILE || strlen(name)!=16 || strcmp(name+12,".log")) { s->status=CB_CORRUPT; return CB_FS_IO; }
    for (size_t i=0;i<12;++i) {
        if (name[i]<'0' || name[i]>'9') { s->status=CB_CORRUPT; return CB_FS_IO; }
        number=number*10+(unsigned)(name[i]-'0');
    }
    if (!number || number>s->active) { s->status=CB_CORRUPT; return CB_FS_IO; }
    if (number==s->active) return CB_FS_OK;
    char path[40]; (void)snprintf(path,sizeof(path),"journal/%s",name);
    cb_fs_handle h; if (s->fs->open(s->fs->ctx,path,CB_FS_READ,&h)!=CB_FS_OK) { s->status=CB_IO_ERROR; return CB_FS_IO; }
    cb_reader_result result; cb_reader_status r=cb_journal_read(s->fs,h,ignore_record,NULL,&result);
    cb_fs_status closed=s->fs->close(s->fs->ctx,h);
    if (r!=CB_READER_OK || closed!=CB_FS_OK || result.segment!=number) {
        s->status=r==CB_READER_NO_MEMORY?CB_INTERNAL:r==CB_READER_IO || closed!=CB_FS_OK?CB_IO_ERROR:CB_CORRUPT; return CB_FS_IO;
    }
    if (!grow((void **)&s->v,&s->cap,s->n,sizeof(*s->v))) { s->status=CB_INTERNAL; return CB_FS_IO; }
    s->v[s->n++]=(cb_checkpoint_segment){number,result.last_sequence}; return CB_FS_OK;
}
static char *dup_text(const char *s)
{ size_t n=strlen(s); char *copy=malloc(n+1); if (copy) memcpy(copy,s,n+1); return copy; }
static void free_steps(step_list *list)
{
    for (size_t i=0;i<list->n;++i) {
        free((void *)list->v[i].directory); free((void *)list->v[i].path);
        free((void *)list->v[i].temporary); free((void *)list->v[i].data);
    }
    free(list->v);
}
static int add_step(step_list *list,cb_checkpoint_action action,const char *directory,const char *path,
                    const char *temporary,char *data,size_t length)
{
    if (!grow((void **)&list->v,&list->cap,list->n,sizeof(*list->v))) { free(data); return 0; }
    char *d=dup_text(directory),*p=dup_text(path),*t=temporary?dup_text(temporary):NULL;
    if (!d || !p || (temporary && !t)) { free(d); free(p); free(t); free(data); return 0; }
    list->v[list->n++]=(cb_checkpoint_step){action,d,p,t,data,length}; return 1;
}
static int temporary_name(cb_store *s,const char *dir,char out[160])
{
    unsigned char bytes[16]; if (s->options.random(s->options.random_ctx,bytes,sizeof(bytes))!=CB_FS_OK) return 0;
    static const char hex[]="0123456789abcdef"; char id[33];
    for (size_t i=0;i<16;++i) { id[i*2]=hex[bytes[i]>>4]; id[i*2+1]=hex[bytes[i]&15]; } id[32]=0;
    int n=snprintf(out,160,"%s/.canban-tmp-%s",dir,id); return n>0 && n<160;
}
static int state_has_board(const cb_state *state,const char *id)
{
    for (size_t i=0;i<cb_state_board_count(state);++i)
        if (yyjson_equals_str(yyjson_obj_get(cb_state_board_at(state,i),"id"),id)) return 1;
    return 0;
}
static int state_has_card(const cb_state *state,const char *board,const char *id)
{
    for (size_t i=0;i<cb_state_card_count(state);++i) {
        yyjson_val *v=cb_state_card_at(state,i);
        if (yyjson_equals_str(yyjson_obj_get(v,"id"),id) && yyjson_equals_str(yyjson_obj_get(v,"board_id"),board)) return 1;
    }
    return 0;
}
static cb_status prepare_steps(cb_store *s,disk_state *disk,step_list *steps)
{
    const cb_state *state=s->core->state;
    for (size_t i=0;i<cb_state_board_count(state);++i) {
        yyjson_val *b=cb_state_board_at(state,i); const char *id=yyjson_get_str(yyjson_obj_get(b,"id"));
        char dir[64],cards[80],path[100],tmp[160];
        (void)snprintf(dir,sizeof(dir),"boards/%s",id); (void)snprintf(cards,sizeof(cards),"%s/cards",dir);
        (void)snprintf(path,sizeof(path),"%s/board.json",dir);
        if (!add_step(steps,CB_CHECKPOINT_MKDIR,"boards",dir,NULL,NULL,0) ||
            !add_step(steps,CB_CHECKPOINT_MKDIR,dir,cards,NULL,NULL,0)) return CB_INTERNAL;
        if (!temporary_name(s,dir,tmp)) return CB_IO_ERROR;
        size_t length=0; char *data=yyjson_val_write(b,YYJSON_WRITE_PRETTY|YYJSON_WRITE_NEWLINE_AT_END,&length);
        if (!data || !add_step(steps,CB_CHECKPOINT_PUT,dir,path,tmp,data,length)) return CB_INTERNAL;
    }
    for (size_t i=0;i<cb_state_card_count(state);++i) {
        yyjson_val *c=cb_state_card_at(state,i); const char *bid=yyjson_get_str(yyjson_obj_get(c,"board_id")),*id=yyjson_get_str(yyjson_obj_get(c,"id"));
        char dir[80],path[128],tmp[160]; (void)snprintf(dir,sizeof(dir),"boards/%s/cards",bid);
        (void)snprintf(path,sizeof(path),"%s/%s.json",dir,id);
        if (!temporary_name(s,dir,tmp)) return CB_IO_ERROR;
        size_t length=0; char *data=yyjson_val_write(c,YYJSON_WRITE_PRETTY|YYJSON_WRITE_NEWLINE_AT_END,&length);
        if (!data || !add_step(steps,CB_CHECKPOINT_PUT,dir,path,tmp,data,length)) return CB_INTERNAL;
    }
    for (size_t i=0;i<disk->cn;++i) if (!state_has_card(state,disk->cards[i].board,disk->cards[i].id)) {
        char dir[80],path[128]; (void)snprintf(dir,sizeof(dir),"boards/%s/cards",disk->cards[i].board);
        (void)snprintf(path,sizeof(path),"%s/%s.json",dir,disk->cards[i].id);
        if (!add_step(steps,CB_CHECKPOINT_DELETE,dir,path,NULL,NULL,0)) return CB_INTERNAL;
    }
    for (size_t i=0;i<disk->bn;++i) if (!state_has_board(state,disk->boards[i].id)) {
        disk_board *b=&disk->boards[i]; char dir[64],path[100]; (void)snprintf(dir,sizeof(dir),"boards/%s",b->id);
        if (b->board_file) { (void)snprintf(path,sizeof(path),"%s/board.json",dir); if (!add_step(steps,CB_CHECKPOINT_DELETE,dir,path,NULL,NULL,0)) return CB_INTERNAL; }
        if (b->cards_dir) { (void)snprintf(path,sizeof(path),"%s/cards",dir); if (!add_step(steps,CB_CHECKPOINT_RMDIR,dir,path,NULL,NULL,0)) return CB_INTERNAL; }
        if (!add_step(steps,CB_CHECKPOINT_RMDIR,"boards",dir,NULL,NULL,0)) return CB_INTERNAL;
    }
    return CB_OK;
}
cb_status cb_store_checkpoint(cb_store *s)
{
    if (!s || !s->core) return CB_INVALID_ARGUMENT;
    if (s->core->writer.poisoned) return CB_OUTCOME_UNKNOWN;
    if (s->degraded) return s->degraded==2?CB_CORRUPT:CB_IO_ERROR;
    cb_fs *fs=s->core->fs; if (!fs->rmdir) return CB_INVALID_ARGUMENT;
    cb_state *snapshot=cb_state_create(); if (!snapshot) return CB_INTERNAL;
    cb_owned_temps temps={0}; cb_load_status load=cb_snapshot_load(fs,snapshot,&temps);
    cb_state_destroy(snapshot);
    if (load!=CB_LOAD_OK) {
        cb_owned_temps_free(&temps);
        if (load==CB_LOAD_CORRUPT) s->degraded=2;
        return load==CB_LOAD_CORRUPT?CB_CORRUPT:load==CB_LOAD_NO_MEMORY?CB_INTERNAL:CB_IO_ERROR;
    }
    if (cb_snapshot_clean_temps(fs,&temps)!=CB_LOAD_OK) { cb_owned_temps_free(&temps); return CB_IO_ERROR; }
    cb_owned_temps_free(&temps);
    disk_state disk={0}; disk.fs=fs; disk.status=CB_OK;
    if (fs->list(fs->ctx,"boards",disk_board_visit,&disk)!=CB_FS_OK && disk.status==CB_OK) disk.status=CB_IO_ERROR;
    step_list steps={0}; segment_list segments={0}; segments.fs=fs; segments.active=s->core->writer.segment; segments.status=CB_OK;
    cb_status result=disk.status;
    if (result==CB_OK) result=prepare_steps(s,&disk,&steps);
    if (result==CB_OK && fs->list(fs->ctx,"journal",segment_entry,&segments)!=CB_FS_OK)
        result=segments.status==CB_OK?CB_IO_ERROR:segments.status;
    if (result==CB_OK) {
        if (segments.n) qsort(segments.v,segments.n,sizeof(*segments.v),segment_cmp);
        cb_manifest manifest=s->core->manifest; manifest.checkpoint_sequence=s->core->writer.sequence;
        cb_checkpoint_status cs=cb_checkpoint_run(fs,&manifest,steps.v,steps.n,segments.v,segments.n,s->core->writer.segment);
        if (cs==CB_CHECKPOINT_OK || cs==CB_CHECKPOINT_RECLAIM_FAILED) {
            s->core->manifest=manifest; s->dirty_transactions=0; s->dirty_since_valid=0;
            if (cs==CB_CHECKPOINT_RECLAIM_FAILED) s->reclaim_pending=1;
            else if (s->reclaim_pending && fs->sync_dir(fs->ctx,"journal")==CB_FS_OK) s->reclaim_pending=0;
            if (s->reclaim_pending) result=CB_IO_ERROR;
        } else {
            if (cs==CB_CHECKPOINT_BEFORE_FRONTIER || cs==CB_CHECKPOINT_FRONTIER_UNKNOWN) s->degraded=1;
            result=cs==CB_CHECKPOINT_INVALID?CB_INTERNAL:CB_IO_ERROR;
        }
    }
    if (result==CB_CORRUPT) s->degraded=2;
    free_steps(&steps); free(segments.v); free(disk.boards); free(disk.cards); return result;
}
/* Retry only reclamation already covered by the durable manifest. Sync even
 * an empty listing: the previous unlink may have succeeded but its sync failed. */
static cb_status retry_reclaim(cb_store *s)
{
    cb_fs *fs=s->core->fs;
    segment_list segments={0}; segments.fs=fs; segments.active=s->core->writer.segment; segments.status=CB_OK;
    cb_status result=CB_OK;
    if (fs->list(fs->ctx,"journal",segment_entry,&segments)!=CB_FS_OK)
        result=segments.status==CB_OK?CB_IO_ERROR:segments.status;
    if (result==CB_OK) {
        if (segments.n) qsort(segments.v,segments.n,sizeof(*segments.v),segment_cmp);
        for (size_t i=0;i<segments.n;++i) {
            if (segments.v[i].last_sequence>s->core->manifest.checkpoint_sequence) break;
            char path[40];
            (void)snprintf(path,sizeof(path),"journal/%012llu.log",(unsigned long long)segments.v[i].number);
            if (cb_snapshot_remove(fs,"journal",path)!=CB_FS_OK) { result=CB_IO_ERROR; break; }
        }
        if (result==CB_OK && fs->sync_dir(fs->ctx,"journal")!=CB_FS_OK) result=CB_IO_ERROR;
    }
    free(segments.v);
    if (result==CB_OK) s->reclaim_pending=0;
    if (result==CB_CORRUPT) s->degraded=2;
    return result;
}
cb_status cb_store_close(cb_store *s)
{
    if (!s) return CB_INVALID_ARGUMENT;
    cb_status result=cb_store_checkpoint(s);
    cb_store_core *core=s->core; cb_fs *fs=core->fs;
    if (cb_writer_close(&core->writer)!=CB_WRITER_OK && result==CB_OK) result=CB_IO_ERROR;
    cb_state_destroy(core->state);
    if (fs->unlock(fs->ctx,core->lock)!=CB_FS_OK && result==CB_OK) result=CB_IO_ERROR;
    free(core); free(s); return result;
}

cb_status cb_store_poll(cb_store *s)
{
    if (!s || !s->core) return CB_INVALID_ARGUMENT;
    if (s->degraded) return s->degraded==2?CB_CORRUPT:CB_IO_ERROR;
    if (s->core->writer.poisoned) return CB_OUTCOME_UNKNOWN;
    if (!s->dirty_transactions) return s->reclaim_pending?retry_reclaim(s):CB_OK;
    if (s->dirty_transactions>=CB_CHECKPOINT_TRANSACTION_LIMIT) return cb_store_checkpoint(s);
    if (!s->dirty_since_valid) return cb_store_checkpoint(s);
    if (s->dirty_since>UINT64_MAX-CB_CHECKPOINT_DELAY_SECONDS) {
        s->clock_anomaly=1;
        return cb_store_checkpoint(s);
    }
    uint64_t now=0;
    if (s->options.monotonic(s->options.monotonic_ctx,&now)!=CB_FS_OK) {
        s->clock_anomaly=1; s->dirty_since_valid=0; return cb_store_checkpoint(s);
    }
    /* A failed clock read at the clean-to-dirty transition or a clock that
     * moved backwards leaves the true deadline unknown. Checkpoint now. */
    if (now<s->last_clock) { s->clock_anomaly=1; s->dirty_since_valid=0; return cb_store_checkpoint(s); }
    s->last_clock=now;
    if (now-s->dirty_since>=CB_CHECKPOINT_DELAY_SECONDS) return cb_store_checkpoint(s);
    return s->reclaim_pending?retry_reclaim(s):CB_OK;
}

cb_status cb_store_health(const cb_store *s)
{
    if (!s || !s->core) return CB_INVALID_ARGUMENT;
    if (s->degraded==2) return CB_CORRUPT;
    if (s->degraded || s->core->writer.poisoned) return CB_REOPEN_REQUIRED;
    return CB_OK;
}

cb_status cb_store_take_clock_anomaly(cb_store *s,int *observed)
{
    if (!s || !s->core || !observed) return CB_INVALID_ARGUMENT;
    *observed=s->clock_anomaly; s->clock_anomaly=0; return CB_OK;
}

cb_status cb_store_maintenance_deadline(const cb_store *s,int *present,uint64_t *deadline)
{
    if (!s || !s->core || !present || !deadline) return CB_INVALID_ARGUMENT;
    *present=0; *deadline=0;
    cb_status health=cb_store_health(s);
    if (health!=CB_OK) return health;
    *present=s->dirty_transactions!=0 || s->reclaim_pending;
    *deadline=0;
    if (*present && !s->reclaim_pending && s->dirty_since_valid &&
        s->dirty_transactions<CB_CHECKPOINT_TRANSACTION_LIMIT &&
        s->dirty_since<=UINT64_MAX-CB_CHECKPOINT_DELAY_SECONDS) {
        *deadline=s->dirty_since+CB_CHECKPOINT_DELAY_SECONDS;
    }
    return CB_OK;
}

