/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Rainer Gerhards and Adiscon GmbH. */
/* Test fixture for omrelp-small-stack.sh (issue #7667).
 *
 * musl (Alpine) gives a new thread only 128 KiB of stack unless the creator
 * sets a size in its pthread_attr_t. This preload makes glibc behave the
 * same way for every attribute object: pthread_attr_init() returns one with
 * a 128 KiB stack size. Code that sets its own size afterwards (as rsyslog
 * does for its default thread attributes) is unaffected, and the main thread
 * keeps its normal stack, as on musl.
 */
#define _GNU_SOURCE

#include <dlfcn.h>
#include <pthread.h>
#include <stddef.h>

#define MUSL_DEFAULT_STACK (128 * 1024)

typedef int (*attr_init_func_t)(pthread_attr_t *attr);

int pthread_attr_init(pthread_attr_t *attr) {
    static attr_init_func_t real_init = NULL;
    int ret;

    if (real_init == NULL) {
        real_init = (attr_init_func_t)dlsym(RTLD_NEXT, "pthread_attr_init");
        if (real_init == NULL) {
            return -1;
        }
    }
    ret = real_init(attr);
    if (ret == 0) {
        pthread_attr_setstacksize(attr, MUSL_DEFAULT_STACK);
    }
    return ret;
}
