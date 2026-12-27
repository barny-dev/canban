#include "system_posix.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <string.h>
int main(void)
{
    unsigned char bytes[16]; char timestamp[21];
    assert(cb_posix_random(NULL,bytes,sizeof(bytes))==CB_FS_OK);
    assert(cb_posix_random(NULL,NULL,1)==CB_FS_INVALID);
    assert(cb_posix_clock(NULL,timestamp)==CB_FS_OK);
    assert(strlen(timestamp)==20 && timestamp[4]=='-' && timestamp[7]=='-' &&
           timestamp[10]=='T' && timestamp[13]==':' && timestamp[16]==':' && timestamp[19]=='Z');
    return 0;
}
