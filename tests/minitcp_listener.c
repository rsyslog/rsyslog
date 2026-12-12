/* SPDX-License-Identifier: Apache-2.0 */

/* Shared listener extracted from minitcpsrvr.c.
 * See minitcpsrvr.c and Git history for contributors.
 *
 * Copyright 2016,2024 Rainer Gerhards and Adiscon GmbH.
 *
 * This file is part of the rsyslog project.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *       http://www.apache.org/licenses/LICENSE-2.0
 *       -or-
 *       see COPYING.ASL20 in the source distribution
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
#include "config.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <unistd.h>
#include <arpa/inet.h>
#include "minitcp_listener.h"

static int bind_family(
    const char *ip, int *port, int family, int exclusive, int reuse_port, int receive_buffer, int retries) {
    struct sockaddr_storage address, bound;
    struct sockaddr_in *v4 = (struct sockaddr_in *)&address;
    struct sockaddr_in6 *v6 = (struct sockaddr_in6 *)&address;
    socklen_t address_len, bound_len = sizeof(bound);
    int fd = socket(family, SOCK_STREAM, 0);
    int opt = 1, tries = 0;
    if (fd < 0) return -1;
    if (receive_buffer > 0 && setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &receive_buffer, sizeof(receive_buffer)) < 0)
        goto fail;
    if (!exclusive && setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) goto fail;
    if (reuse_port) {
#ifdef SO_REUSEPORT
        if (setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &opt, sizeof(opt)) < 0) goto fail;
#else
        errno = ENOTSUP;
        goto fail;
#endif
    }
    memset(&address, 0, sizeof(address));
    if (family == AF_INET6) {
        int dual = 0;
        if (setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &dual, sizeof(dual)) < 0) goto fail;
        v6->sin6_family = AF_INET6;
        v6->sin6_addr = in6addr_any;
        v6->sin6_port = htons(*port);
        address_len = sizeof(*v6);
    } else {
        v4->sin_family = AF_INET;
        v4->sin_addr.s_addr = ip ? inet_addr(ip) : htonl(INADDR_ANY);
        v4->sin_port = htons(*port);
        address_len = sizeof(*v4);
    }
    while (bind(fd, (struct sockaddr *)&address, address_len) < 0) {
        if (errno != EADDRINUSE || tries++ >= retries) goto fail;
        sleep(1);
    }
    if (getsockname(fd, (struct sockaddr *)&bound, &bound_len) < 0) goto fail;
    *port = family == AF_INET6 ? ntohs(((struct sockaddr_in6 *)&bound)->sin6_port)
                               : ntohs(((struct sockaddr_in *)&bound)->sin_port);
    return fd;
fail: {
    int saved_errno = errno;
    close(fd);
    errno = saved_errno;
    return -1;
}
}

int minitcp_listener_open(const char *ip, int *port, int exclusive, int reuse_port, int receive_buffer, int retries) {
    int fd;
    if (ip == NULL) {
        fd = bind_family(NULL, port, AF_INET6, exclusive, reuse_port, receive_buffer, retries);
        if (fd >= 0) return fd;
    }
    return bind_family(ip, port, AF_INET, exclusive, reuse_port, receive_buffer, retries);
}

int minitcp_listener_publish(const char *path, int port) {
    size_t len = strlen(path) + sizeof(".XXXXXX");
    char *tmp = malloc(len);
    FILE *stream;
    int fd, failed, saved_errno;
    if (!tmp) return -1;
    snprintf(tmp, len, "%s.XXXXXX", path);
    fd = mkstemp(tmp);
    if (fd < 0) {
        free(tmp);
        return -1;
    }
    stream = fdopen(fd, "w");
    if (!stream) {
        saved_errno = errno;
        close(fd);
        unlink(tmp);
        free(tmp);
        errno = saved_errno;
        return -1;
    }
    failed = fprintf(stream, "%d\n", port) < 0;
    saved_errno = errno;
    if (fclose(stream) != 0 && !failed) {
        failed = 1;
        saved_errno = errno;
    }
    if (!failed && rename(tmp, path) != 0) {
        failed = 1;
        saved_errno = errno;
    }
    if (failed) unlink(tmp);
    free(tmp);
    if (failed) {
        errno = saved_errno;
        return -1;
    }
    return 0;
}
