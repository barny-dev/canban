#define _DARWIN_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#include "system_posix.h"
#include <errno.h>
#include <fcntl.h>
#include <time.h>
#include <unistd.h>
#include <limits.h>

cb_fs_status cb_posix_random(void *ctx, unsigned char *out, size_t length)
{
    (void)ctx;
    if (!out && length) return CB_FS_INVALID;
    int fd;
    do { fd=open("/dev/urandom",O_RDONLY|O_CLOEXEC); } while (fd<0 && errno==EINTR);
    if (fd<0) return CB_FS_IO;
    size_t off=0;
    while (off<length) {
        size_t remain=length-off; if (remain>(size_t)SSIZE_MAX) remain=(size_t)SSIZE_MAX;
        ssize_t n=read(fd,out+off,remain);
        if (n<0 && errno==EINTR) continue;
        if (n<=0) { (void)close(fd); return CB_FS_IO; }
        off+=(size_t)n;
    }
    return close(fd)==0 ? CB_FS_OK : CB_FS_IO;
}
cb_fs_status cb_posix_clock(void *ctx, char out[21])
{
    (void)ctx;
    if (!out) return CB_FS_INVALID;
    out[0]='\0';
    time_t now=time(NULL); if (now==(time_t)-1) return CB_FS_IO;
    struct tm tm;
    if (!gmtime_r(&now,&tm) || tm.tm_year < -1899 || tm.tm_year > 8099) return CB_FS_IO;
    return strftime(out,21,"%Y-%m-%dT%H:%M:%SZ",&tm)==20 ? CB_FS_OK : CB_FS_IO;
}

cb_fs_status cb_posix_monotonic(void *ctx,uint64_t *seconds)
{
    (void)ctx; if (seconds) *seconds=0; if (!seconds) return CB_FS_INVALID;
    struct timespec value; if (clock_gettime(CLOCK_MONOTONIC,&value) || value.tv_sec<0) return CB_FS_IO;
    *seconds=(uint64_t)value.tv_sec; return CB_FS_OK;
}
