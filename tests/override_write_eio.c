/* SPDX-License-Identifier: Apache-2.0 */
/* Makes write() to the file whose name ends with RSYSLOG_TEST_WRITE_EIO_SUFFIX
 * fail with EIO, like a dying disk or a network file system that lost its
 * server. RSYSLOG_TEST_WRITE_EIO_COUNT sets how many writes fail; a negative
 * value or no value makes every write to that file fail. All other writes go
 * through unchanged. Used by omfile-write-eio-retry-limit.sh.
 */
#define _GNU_SOURCE

#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef ssize_t (*write_func_t)(int fd, const void *buf, size_t count);

static pthread_mutex_t fail_mutex = PTHREAD_MUTEX_INITIALIZER;
static long failed;

static int is_target(const int fd) {
    const char *const suffix = getenv("RSYSLOG_TEST_WRITE_EIO_SUFFIX");
    char link[64];
    char path[4096];
    ssize_t len;
    size_t suffix_len;

    if (suffix == NULL || *suffix == '\0') return 0;
    snprintf(link, sizeof(link), "/proc/self/fd/%d", fd);
    len = readlink(link, path, sizeof(path) - 1);
    if (len <= 0) return 0;
    path[len] = '\0';
    suffix_len = strlen(suffix);
    return (size_t)len >= suffix_len && strcmp(path + len - suffix_len, suffix) == 0;
}

static int claim_failure(void) {
    const char *const count = getenv("RSYSLOG_TEST_WRITE_EIO_COUNT");
    const long limit = (count == NULL) ? -1 : atol(count);
    int claimed;

    pthread_mutex_lock(&fail_mutex);
    claimed = (limit < 0 || failed < limit);
    if (claimed) ++failed;
    pthread_mutex_unlock(&fail_mutex);
    return claimed;
}

ssize_t write(int fd, const void *buf, size_t count) {
    static write_func_t real_write;

    if (real_write == NULL) {
        real_write = (write_func_t)dlsym(RTLD_NEXT, "write");
        if (real_write == NULL) {
            errno = ENOSYS;
            return -1;
        }
    }
    if (is_target(fd) && claim_failure()) {
        errno = EIO;
        return -1;
    }
    return real_write(fd, buf, count);
}
