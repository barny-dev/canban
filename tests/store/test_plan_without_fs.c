#include "planner.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <string.h>

static cb_fs_status random_id(void *ctx,unsigned char *out,size_t size)
{
    unsigned *seed=ctx;
    ++*seed; memset(out,(int)(*seed & 255),size); return CB_FS_OK;
}
#define SLICE(s) (cb_slice){s,sizeof(s)-1}
int main(void)
{
    cb_store_core core={0}; core.state=cb_state_create(); assert(core.state);
    unsigned a=0,b=0; cb_plan *first=NULL,*second=NULL;
    assert(cb_plan_board_create(&core,random_id,&a,SLICE("CB"),SLICE("Board"),SLICE(""),&first)==CB_PLAN_OK);
    assert(cb_plan_board_create(&core,random_id,&b,SLICE("CB"),SLICE("Board"),SLICE(""),&second)==CB_PLAN_OK);
    size_t an=0,bn=0; const char *ap=cb_plan_changes(first,&an),*bp=cb_plan_changes(second,&bn);
    assert(ap && bp && an==bn && !memcmp(ap,bp,an));
    assert(cb_state_board_count(core.state)==0);
    assert(cb_state_board_count(cb_plan_result_state(first,&core))==1);
    cb_plan_destroy(first); cb_plan_destroy(second);
    cb_plan *invalid=NULL;
    assert(cb_plan_board_create(&core,random_id,&a,SLICE("1"),SLICE("Board"),SLICE(""),&invalid)==CB_PLAN_INVALID && !invalid);
    assert(cb_state_board_count(core.state)==0);
    cb_state_destroy(core.state); return 0;
}
