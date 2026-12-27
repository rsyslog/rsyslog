/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Copyright 2026 Rainer Gerhards and Adiscon GmbH.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 */

/*
 * LD_PRELOAD fixture: gnutls_record_recv() returns at most SHORT_READ bytes when it is
 * called with the full receive buffer of nsd_gtls. The rest of the TLS record then
 * really is pending inside the library, a case that a library may produce but
 * that a test cannot provoke from the network. Reads of any other size pass
 * unchanged, so the driver gets the rest with its second read.
 *
 * When OVERRIDE_TLS_SHORT_READ_MARKER names a file, it is created with the first
 * shortened read that left data pending, so the test can prove that the fixture
 * was effective.
 */
#include "config.h" /* _GNU_SOURCE, for RTLD_NEXT on older glibc */
#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <gnutls/gnutls.h>

#define DRIVER_RCVBUF (16 * 1024 + 1) /* NSD_GTLS_MAX_RCVBUF */
#define SHORT_READ 1000

typedef ssize_t (*recv_func_t)(gnutls_session_t, void *, size_t);

static recv_func_t real_recv;
static pthread_once_t resolve_once = PTHREAD_ONCE_INIT;
static pthread_once_t marker_once = PTHREAD_ONCE_INIT;

static void resolve_recv(void) {
    real_recv = (recv_func_t)dlsym(RTLD_NEXT, "gnutls_record_recv");
    if (real_recv == NULL) {
        fputs("TLS short read fixture: cannot resolve gnutls_record_recv\n", stderr);
        _exit(2);
    }
}

static void write_marker(void) {
    const char *const marker = getenv("OVERRIDE_TLS_SHORT_READ_MARKER");
    if (marker == NULL) return;
    const int fd = open(marker, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0 || close(fd) != 0) _exit(2);
}

ssize_t gnutls_record_recv(gnutls_session_t session, void *buf, size_t len) {
    pthread_once(&resolve_once, resolve_recv);
    if (len != DRIVER_RCVBUF) return real_recv(session, buf, len);
    const ssize_t ret = real_recv(session, buf, SHORT_READ);
    /* The direct call also keeps the library as a dependency, so RTLD_NEXT finds
     * it although rsyslog loads the driver with local scope. */
    if (ret > 0 && gnutls_record_check_pending(session) > 0) pthread_once(&marker_once, write_marker);
    return ret;
}
