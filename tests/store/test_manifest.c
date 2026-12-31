#include "manifest.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdlib.h>
#include <string.h>
int main(void)
{
    cb_manifest m={{0},42}, decoded; char *out=NULL; size_t n=0;
    memcpy(m.database_id,"0123456789abcdef0123456789abcdef",33);
    assert(cb_manifest_encode(&m,&out,&n)==CB_MANIFEST_OK && n==strlen(out));
    assert(cb_manifest_decode(out,n,&decoded)==CB_MANIFEST_OK);
    assert(!strcmp(decoded.database_id,m.database_id) && decoded.checkpoint_sequence==42);
    free(out);
    const char *dup="{\"format_version\":1,\"format_version\":1,\"database_id\":\"0123456789abcdef0123456789abcdef\",\"checkpoint_sequence\":0}";
    assert(cb_manifest_decode(dup,strlen(dup),&decoded)==CB_MANIFEST_INVALID);
    const char *version="{\"format_version\":2,\"database_id\":\"0123456789abcdef0123456789abcdef\",\"checkpoint_sequence\":0}";
    assert(cb_manifest_decode(version,strlen(version),&decoded)==CB_MANIFEST_UNSUPPORTED);
    const char *future="{\"format_version\":2,\"new_field\":true}";
    assert(cb_manifest_decode(future,strlen(future),&decoded)==CB_MANIFEST_UNSUPPORTED);
    const char *changed="{\"format_version\":2,\"database_id\":42}";
    assert(cb_manifest_decode(changed,strlen(changed),&decoded)==CB_MANIFEST_UNSUPPORTED);
    const char *overflow="{\"format_version\":1,\"database_id\":\"0123456789abcdef0123456789abcdef\",\"checkpoint_sequence\":9007199254740992}";
    assert(cb_manifest_decode(overflow,strlen(overflow),&decoded)==CB_MANIFEST_INVALID);
    return 0;
}
