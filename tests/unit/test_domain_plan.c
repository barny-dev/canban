#include "planner.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdlib.h>
#include <string.h>
static size_t none(const void *p) { (void)p; return 0; }
static yyjson_val *missing(const void *p,size_t n) { (void)p; (void)n; return NULL; }
#define SLICE(s) (cb_slice){s,sizeof(s)-1}
int main(void)
{
    int empty=0; cb_domain_view v={&empty,none,none,missing,missing};
    unsigned char ids[64]; for (size_t i=0;i<4;++i) memset(ids+i*16,(int)i+1,16);
    cb_domain_inputs in={0}; cb_domain_needed need; uint64_t actual;
    cb_command command={0}; command.kind=CB_BOARD_CREATE;
    command.as.board_create.prefix=SLICE("CB"); command.as.board_create.name=SLICE("Board");
    command.as.board_create.description=SLICE("");
    cb_domain_plan *first=NULL,*second=NULL;
    assert(cb_domain_plan_command(&v,&command,&in,&need,&first,&actual)==CB_PLAN_IO && need==CB_DOMAIN_ID && !first);
    in.random_bytes=ids; in.id_count=4;
    assert(cb_domain_plan_command(&v,&command,&in,&need,&first,&actual)==CB_PLAN_OK && need==CB_DOMAIN_NOTHING);
    assert(cb_domain_plan_command(&v,&command,&in,&need,&second,&actual)==CB_PLAN_OK && need==CB_DOMAIN_NOTHING);
    assert(first->change_count==1 && !first->changes[0].is_card && !first->changes[0].is_delete);
    assert(!strcmp(first->changes[0].board_id,second->changes[0].board_id));
    size_t an=0,bn=0; char *ap=yyjson_mut_val_write(first->changes[0].image,0,&an);
    char *bp=yyjson_mut_val_write(second->changes[0].image,0,&bn);
    assert(ap && bp && an==bn && !memcmp(ap,bp,an)); free(ap); free(bp);
    cb_domain_plan_destroy(first); cb_domain_plan_destroy(second);
    command.as.board_create.prefix=SLICE("1"); first=NULL;
    assert(cb_domain_plan_command(&v,&command,&in,&need,&first,&actual)==CB_PLAN_INVALID && !first && need==CB_DOMAIN_NOTHING);
    return 0;
}
