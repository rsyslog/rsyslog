/* SPDX-License-Identifier: Apache-2.0 */
/* LD_PRELOAD test shim: makes epoll_ctl(EPOLL_CTL_ADD) fail with ENOMEM while
 * the marker file named by RSYSLOG_TEST_EPOLL_CTL_FAIL_MARKER exists. The test
 * creates/removes the marker to exercise epoll-registration failure paths; all
 * other calls pass through to the real epoll_ctl. */

#define _GNU_SOURCE
#include "config.h"

#include <dlfcn.h>
#include <errno.h>
#include <stdlib.h>
#include <sys/epoll.h>
#include <unistd.h>

typedef int (*epoll_ctl_func_t)(int epfd, int op, int fd, struct epoll_event *event);

static epoll_ctl_func_t real_epoll_ctl = NULL;

static void __attribute__((constructor)) init_real_epoll_ctl(void) {
    real_epoll_ctl = (epoll_ctl_func_t)dlsym(RTLD_NEXT, "epoll_ctl");
}

int epoll_ctl(int epfd, int op, int fd, struct epoll_event *event) {
    const char *const marker = getenv("RSYSLOG_TEST_EPOLL_CTL_FAIL_MARKER");

    if (op == EPOLL_CTL_ADD && marker != NULL && marker[0] != '\0' && access(marker, F_OK) == 0) {
        errno = ENOMEM;
        return -1;
    }

    if (real_epoll_ctl == NULL) {
        errno = ENOSYS;
        return -1;
    }

    return real_epoll_ctl(epfd, op, fd, event);
}
