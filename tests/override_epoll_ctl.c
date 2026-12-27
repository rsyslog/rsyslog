/* SPDX-License-Identifier: Apache-2.0 */
/* Inject one ENOMEM for an accepted socket on the published imptcp port.
 * The daemon can still be registering its imdiag listeners at this point. */

#define _GNU_SOURCE
#include "config.h"

#include <arpa/inet.h>
#include <dlfcn.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>

typedef int (*epoll_ctl_func_t)(int epfd, int op, int fd, struct epoll_event *event);

static epoll_ctl_func_t real_epoll_ctl = NULL;

static void __attribute__((constructor)) init_real_epoll_ctl(void) {
    real_epoll_ctl = (epoll_ctl_func_t)dlsym(RTLD_NEXT, "epoll_ctl");
}

static int consume_marker(const char *const marker, const int fd) {
    struct sockaddr_in local = {0};
    socklen_t len = sizeof(local);
    int listener = 0;
    socklen_t optlen = sizeof(listener);
    unsigned int port = 0;

    if (getsockname(fd, (struct sockaddr *)&local, &len) != 0 || local.sin_family != AF_INET ||
        getsockopt(fd, SOL_SOCKET, SO_ACCEPTCONN, &listener, &optlen) != 0 || listener) {
        return 0;
    }

    FILE *const fp = fopen(marker, "r");
    if (fp == NULL) return 0;
    const int matched = fscanf(fp, "%u", &port) == 1 && port != 0 && port == ntohs(local.sin_port);
    fclose(fp);
    return matched && unlink(marker) == 0;
}

int epoll_ctl(int epfd, int op, int fd, struct epoll_event *event) {
    const char *const marker = getenv("RSYSLOG_TEST_EPOLL_CTL_FAIL_MARKER");

    if (op == EPOLL_CTL_ADD && marker != NULL && marker[0] != '\0' && consume_marker(marker, fd)) {
        errno = ENOMEM;
        return -1;
    }

    if (real_epoll_ctl == NULL) {
        errno = ENOSYS;
        return -1;
    }

    return real_epoll_ctl(epfd, op, fd, event);
}
