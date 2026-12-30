/* SPDX-License-Identifier: Apache-2.0 */
/* LD_PRELOAD helper for the testbench: a file whose name ends in
 * ".highfd-fifo" is opened normally and then moved to a descriptor number
 * >= 2000 (above FD_SETSIZE), as happens in daemons with a raised
 * RLIMIT_NOFILE and many open files. All other opens are passed through.
 * Used by ompipe-high-fd.sh. The test raises the soft fd limit first.
 */
#include "config.h"
/* On 32-bit systems, large file support renames open() to open64(). Both are
 * defined here, so it must be off. */
#undef _FILE_OFFSET_BITS
#undef _TIME_BITS
#ifndef _GNU_SOURCE
    #define _GNU_SOURCE
#endif
#include <dlfcn.h>
#include <fcntl.h>
#include <stdarg.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

#define HIGHFD_SUFFIX ".highfd-fifo"
#define HIGHFD_MIN 2000

static int moveHigh(const char *path, int fd) {
    const size_t len = strlen(path);
    const size_t slen = sizeof(HIGHFD_SUFFIX) - 1;
    if (fd < 0 || len < slen || strcmp(path + len - slen, HIGHFD_SUFFIX) != 0) return fd;
    const int high = fcntl(fd, F_DUPFD_CLOEXEC, HIGHFD_MIN);
    if (high < 0) return fd;
    close(fd);
    return high;
}

int open(const char *path, int flags, ...) {
    static int (*real_open)(const char *, int, ...) = NULL;
    mode_t mode = 0;
    if (flags & O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = (mode_t)va_arg(ap, int);
        va_end(ap);
    }
    if (real_open == NULL) real_open = (int (*)(const char *, int, ...))dlsym(RTLD_NEXT, "open");
    return moveHigh(path, real_open(path, flags, mode));
}

int open64(const char *path, int flags, ...) {
    static int (*real_open64)(const char *, int, ...) = NULL;
    mode_t mode = 0;
    if (flags & O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = (mode_t)va_arg(ap, int);
        va_end(ap);
    }
    if (real_open64 == NULL) real_open64 = (int (*)(const char *, int, ...))dlsym(RTLD_NEXT, "open64");
    return moveHigh(path, real_open64(path, flags, mode));
}
