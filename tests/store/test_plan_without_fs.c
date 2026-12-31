#include "planner.h"
#include "planner_internal.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdlib.h>
#include <string.h>

static cb_fs_status random_id(void *ctx,unsigned char *out,size_t size)
{
    unsigned *seed=ctx;
    ++*seed; memset(out,(int)(*seed & 255),size); return CB_FS_OK;
}
static cb_fs_status failing_random(void *ctx,unsigned char *out,size_t size)
{
    unsigned *seed=ctx;
    if (*seed==2) return CB_FS_IO;
    return random_id(ctx,out,size);
}
#define SLICE(s) (cb_slice){s,sizeof(s)-1}
int main(void)
{
    assert(cb_plan_writer_status(CB_WRITER_NO_MEMORY)==CB_PLAN_NO_MEMORY);
    assert(cb_plan_writer_status(CB_WRITER_IO)==CB_PLAN_IO);
    assert(cb_plan_writer_status(CB_WRITER_OUTCOME_UNKNOWN)==CB_PLAN_OUTCOME_UNKNOWN);
    assert(cb_plan_writer_status(CB_WRITER_INVALID)==CB_PLAN_INVALID);
    cb_store_core core={0}; core.state=cb_state_create(); assert(core.state);
    unsigned a=0,b=0; cb_plan *first=NULL,*second=NULL;
    assert(cb_plan_board_create(&core,random_id,&a,SLICE("CB"),SLICE("Board"),SLICE(""),&first)==CB_PLAN_OK);
    assert(cb_plan_board_create(&core,random_id,&b,SLICE("CB"),SLICE("Board"),SLICE(""),&second)==CB_PLAN_OK);
    assert(a==4 && b==4); /* Replanning must reuse earlier generated IDs. */
    assert(first->domain->change_count==1 && second->domain->change_count==1 && !first->candidate && !first->payload);
    assert(!first->domain->changes[0].is_card && !first->domain->changes[0].is_delete);
    assert(!strcmp(first->domain->changes[0].board_id,second->domain->changes[0].board_id));
    size_t an=0,bn=0; char *ap=yyjson_mut_val_write(first->domain->changes[0].image,0,&an),*bp=yyjson_mut_val_write(second->domain->changes[0].image,0,&bn);
    assert(ap && bp && an==bn && !memcmp(ap,bp,an));
    free(ap); free(bp);
    assert(cb_state_board_count(core.state)==0);
    assert(cb_plan_prepare(&core,first)==CB_PLAN_OK);
    assert(cb_state_board_count(cb_plan_result_state(first,&core))==1);
    cb_plan_destroy(first); cb_plan_destroy(second);
    cb_plan *invalid=NULL;
    assert(cb_plan_board_create(&core,random_id,&a,SLICE("1"),SLICE("Board"),SLICE(""),&invalid)==CB_PLAN_INVALID && !invalid);
    assert(a==4); /* Validation failures never request platform inputs. */
    assert(cb_state_board_count(core.state)==0);
    unsigned fail_after_two=0;
    assert(cb_plan_board_create(&core,failing_random,&fail_after_two,SLICE("CB"),SLICE("Board"),SLICE(""),&invalid)==CB_PLAN_IO && !invalid);
    assert(fail_after_two==2 && cb_state_board_count(core.state)==0);
    cb_state_destroy(core.state); return 0;
}
