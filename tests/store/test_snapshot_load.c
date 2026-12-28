#include "snapshot_load.h"
#include "snapshot.h"
#include "sim_fs.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdlib.h>
#include <string.h>
int main(void)
{
    const char *id="0123456789abcdef0123456789abcdef";
    const char *dir="boards/0123456789abcdef0123456789abcdef";
    const char *file="boards/0123456789abcdef0123456789abcdef/board.json";
    const char *tmp="boards/0123456789abcdef0123456789abcdef/.canban-tmp-0000000000000000000000000000000a";
    const char *pending="boards/0123456789abcdef0123456789abcdef/.canban-tmp-0000000000000000000000000000000b";
    const char *json="{\"id\":\"0123456789abcdef0123456789abcdef\",\"prefix\":\"CB\",\"name\":\"Board\",\"description\":\"\",\"revision\":1,\"next_card_number\":1,\"columns\":[{\"id\":\"0123456789abcdef0123456789abcdee\",\"name\":\"Backlog\"}],\"labels\":[]}";
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    assert(fs->mkdir(fs->ctx,"boards")==CB_FS_OK && fs->sync_dir(fs->ctx,"")==CB_FS_OK);
    assert(fs->mkdir(fs->ctx,dir)==CB_FS_OK && fs->sync_dir(fs->ctx,"boards")==CB_FS_OK);
    assert(cb_snapshot_write(fs,dir,tmp,file,json,strlen(json))==CB_FS_OK);
    cb_fs_handle h; assert(fs->open(fs->ctx,pending,CB_FS_CREATE_EXCLUSIVE,&h)==CB_FS_OK);
    assert(fs->close(fs->ctx,h)==CB_FS_OK && fs->sync_dir(fs->ctx,dir)==CB_FS_OK);
    cb_state *state=cb_state_create(); assert(state); cb_owned_temps temps;
    assert(cb_snapshot_load(fs,state,&temps)==CB_LOAD_OK && temps.len==1);
    assert(cb_state_board_count(state)==1 && cb_state_validate_all(state)==CB_STATE_VALID);
    assert(!strcmp(yyjson_get_str(yyjson_obj_get(cb_state_board_at(state,0),"id")),id));
    assert(cb_snapshot_clean_temps(fs,&temps)==CB_LOAD_OK); cb_owned_temps_free(&temps);
    assert(fs->open(fs->ctx,pending,CB_FS_READ,&h)==CB_FS_NOT_FOUND);
    cb_state_destroy(state);
    const char *escaped="{\"id\":\"0123456789abcdef0123456789abcdef\",\"prefix\":\"CB\",\"name\":\"A \\\"B\\\\C\",\"description\":\"\",\"revision\":1,\"next_card_number\":1,\"columns\":[{\"id\":\"0123456789abcdef0123456789abcdee\",\"name\":\"Backlog\"}],\"labels\":[]}";
    size_t size=5000+strlen(escaped); char *spaced=malloc(size); assert(spaced);
    memset(spaced,' ',5000); memcpy(spaced+5000,escaped,strlen(escaped));
    assert(cb_snapshot_write(fs,dir,tmp,file,spaced,size)==CB_FS_OK); free(spaced);
    state=cb_state_create(); assert(state);
    assert(cb_snapshot_load(fs,state,&temps)==CB_LOAD_OK);
    assert(!strcmp(yyjson_get_str(yyjson_obj_get(cb_state_board_at(state,0),"name")),"A \"B\\C"));
    cb_owned_temps_free(&temps); cb_state_destroy(state);
    const char *invalid[]={"", " \t\r\n", "1 2", "tru e", "\"unterminated", "{\"id\":1,\"id\":2}"};
    for (size_t i=0;i<sizeof(invalid)/sizeof(invalid[0]);++i) {
        assert(cb_snapshot_write(fs,dir,tmp,file,invalid[i],strlen(invalid[i]))==CB_FS_OK);
        state=cb_state_create(); assert(state);
        assert(cb_snapshot_load(fs,state,&temps)==CB_LOAD_CORRUPT);
        cb_owned_temps_free(&temps); cb_state_destroy(state);
    }
    state=cb_state_create(); assert(state);
    assert(fs->open(fs->ctx,"boards/0123456789abcdef0123456789abcdef/unexpected",CB_FS_CREATE_EXCLUSIVE,&h)==CB_FS_OK);
    assert(fs->close(fs->ctx,h)==CB_FS_OK);
    assert(cb_snapshot_load(fs,state,&temps)==CB_LOAD_CORRUPT);
    cb_owned_temps_free(&temps); cb_state_destroy(state); cb_sim_fs_destroy(sim); return 0;
}
