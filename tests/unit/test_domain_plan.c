#include "planner.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdlib.h>
#include <string.h>
static size_t none(const void *p) { (void)p; return 0; }
static yyjson_val *missing(const void *p,size_t n) { (void)p; (void)n; return NULL; }
static int random_id(void *p,unsigned char *out,size_t n)
{ unsigned *seed=p; ++*seed; memset(out,(int)(*seed & 255),n); return 0; }
#define SLICE(s) (cb_slice){s,sizeof(s)-1}
int main(void)
{
    int empty=0; cb_domain_view v={&empty,none,none,missing,missing};
    unsigned a=0,b=0; cb_domain_plan *first=NULL,*second=NULL;
    assert(cb_domain_plan_board_create(&v,random_id,&a,SLICE("CB"),SLICE("Board"),SLICE(""),&first)==CB_PLAN_OK);
    assert(cb_domain_plan_board_create(&v,random_id,&b,SLICE("CB"),SLICE("Board"),SLICE(""),&second)==CB_PLAN_OK);
    assert(first->change_count==1 && !first->changes[0].is_card && !first->changes[0].is_delete);
    assert(!strcmp(first->changes[0].board_id,second->changes[0].board_id));
    size_t an=0,bn=0; char *ap=yyjson_mut_val_write(first->changes[0].image,0,&an);
    char *bp=yyjson_mut_val_write(second->changes[0].image,0,&bn);
    assert(ap && bp && an==bn && !memcmp(ap,bp,an)); free(ap); free(bp);
    cb_domain_plan_destroy(first); cb_domain_plan_destroy(second);
    cb_domain_plan *invalid=NULL;
    assert(cb_domain_plan_board_create(&v,random_id,&a,SLICE("1"),SLICE("Board"),SLICE(""),&invalid)==CB_PLAN_INVALID && !invalid);
    return 0;
}
