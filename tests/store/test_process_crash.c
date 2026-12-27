#define _DARWIN_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#include "canban/store.h"
#include "canban/posix.h"
#include <yyjson.h>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#define SLICE(s) (cb_slice){s,sizeof(s)-1}
int main(void)
{
    char root[]="/tmp/canban-process-XXXXXX"; assert(mkdtemp(root));
    int ready[2]; assert(pipe(ready)==0); pid_t child=fork(); assert(child>=0);
    if (!child) {
        close(ready[0]); cb_fs fs;
        if (cb_posix_fs_create(root,&fs)!=CB_FS_OK) _exit(1);
        cb_store_options opts={cb_posix_random,NULL,cb_posix_clock,NULL,cb_posix_monotonic,NULL}; cb_store *store=NULL;
        if (cb_store_create(&fs,&opts,&store)!=CB_OK) _exit(2);
        cb_command command={0}; cb_commit_result result;
        command.kind=CB_BOARD_CREATE; command.as.board_create.prefix=SLICE("CB"); command.as.board_create.name=SLICE("Board"); command.as.board_create.description=SLICE("");
        if (cb_store_execute(store,&command,&result)!=CB_OK || result.maintenance_status!=CB_OK) _exit(3);
        cb_commit_result_free(&result);
        if (write(ready[1],"x",1)!=1) _exit(4);
        for (;;) pause();
    }
    close(ready[1]); char signal_byte; assert(read(ready[0],&signal_byte,1)==1); close(ready[0]);
    cb_fs fs; assert(cb_posix_fs_create(root,&fs)==CB_FS_OK);
    cb_store_options opts={cb_posix_random,NULL,cb_posix_clock,NULL,cb_posix_monotonic,NULL}; cb_store *store=NULL;
    assert(cb_store_open(&fs,&opts,&store)==CB_BUSY && !store);
    assert(kill(child,SIGKILL)==0); int child_status; assert(waitpid(child,&child_status,0)==child && WIFSIGNALED(child_status));
    assert(cb_store_open(&fs,&opts,&store)==CB_OK);
    cb_query q={0}; q.kind=CB_LIST_BOARDS; cb_query_result result;
    assert(cb_store_query(store,&q,&result)==CB_OK && result.sequence==1);
    yyjson_doc *doc=yyjson_read(result.json,result.length,0); assert(doc && yyjson_arr_size(yyjson_doc_get_root(doc))==1);
    char board[33]; memcpy(board,yyjson_get_str(yyjson_obj_get(yyjson_arr_get(yyjson_doc_get_root(doc),0),"id")),33);
    yyjson_doc_free(doc); cb_query_result_free(&result); assert(cb_store_close(store)==CB_OK);
    char dir[64],path[100]; (void)snprintf(dir,sizeof(dir),"boards/%s",board);
    (void)snprintf(path,sizeof(path),"%s/board.json",dir); assert(fs.unlink(fs.ctx,path)==CB_FS_OK);
    (void)snprintf(path,sizeof(path),"%s/cards",dir); assert(fs.rmdir(fs.ctx,path)==CB_FS_OK);
    assert(fs.rmdir(fs.ctx,dir)==CB_FS_OK && fs.rmdir(fs.ctx,"boards")==CB_FS_OK);
    assert(fs.unlink(fs.ctx,"journal/000000000001.log")==CB_FS_OK && fs.rmdir(fs.ctx,"journal")==CB_FS_OK);
    assert(fs.unlink(fs.ctx,"database.json")==CB_FS_OK && fs.unlink(fs.ctx,"database.lock")==CB_FS_OK);
    cb_posix_fs_destroy(&fs); assert(rmdir(root)==0); return 0;
}
