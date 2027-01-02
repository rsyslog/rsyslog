/* SPDX-License-Identifier: Apache-2.0 */
/* Make rsyslogd daemonize exactly while imdiag's timeoutGuard thread owns its
 * mutex. The guard waits before its first lock until the main thread enters
 * fork(), and fork() waits until the guard owns the lock. The child records in
 * RSYSLOG_TEST_FORK_LOCK_MARKER that it inherited the locked mutex. All waits
 * are bounded, so a changed startup order fails the test instead of hanging. */

#define _GNU_SOURCE
#include "config.h"

#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define WAIT_STEPS 3000 /* of 10 ms each */

static int (*real_mutex_lock)(pthread_mutex_t *) = NULL;
static pid_t (*real_fork)(void) = NULL;
static pthread_t main_thread;
static int initialized = 0;
static int in_fork = 0;
static int lock_held = 0;
static int fork_done = 0;

static void __attribute__((constructor)) init_overrides(void) {
    real_mutex_lock = (int (*)(pthread_mutex_t *))dlsym(RTLD_NEXT, "pthread_mutex_lock");
    real_fork = (pid_t(*)(void))dlsym(RTLD_NEXT, "fork");
    main_thread = pthread_self();
    __atomic_store_n(&initialized, 1, __ATOMIC_RELEASE);
}

static void wait_flag(const int *const flag) {
    const struct timespec step = {.tv_sec = 0, .tv_nsec = 10000000};
    for (int i = 0; i < WAIT_STEPS && !__atomic_load_n(flag, __ATOMIC_ACQUIRE); ++i) {
        nanosleep(&step, NULL);
    }
}

static int called_from_imdiag(void *const caller) {
    Dl_info info;
    return dladdr(caller, &info) != 0 && info.dli_fname != NULL && strstr(info.dli_fname, "imdiag") != NULL;
}

int pthread_mutex_lock(pthread_mutex_t *mutex) {
    if (real_mutex_lock == NULL) {
        real_mutex_lock = (int (*)(pthread_mutex_t *))dlsym(RTLD_NEXT, "pthread_mutex_lock");
        if (real_mutex_lock == NULL) return ENOSYS;
    }
    /* Before the fork, the guard is the only imdiag thread besides main. */
    const int is_guard = __atomic_load_n(&initialized, __ATOMIC_ACQUIRE) &&
                         !__atomic_load_n(&fork_done, __ATOMIC_ACQUIRE) &&
                         !pthread_equal(pthread_self(), main_thread) && called_from_imdiag(__builtin_return_address(0));
    if (is_guard) wait_flag(&in_fork);
    const int ret = real_mutex_lock(mutex);
    if (is_guard && ret == 0) {
        __atomic_store_n(&lock_held, 1, __ATOMIC_RELEASE);
        wait_flag(&fork_done);
    }
    return ret;
}

pid_t fork(void) {
    if (real_fork == NULL) {
        errno = ENOSYS;
        return -1;
    }
    if (__atomic_load_n(&fork_done, __ATOMIC_ACQUIRE)) return real_fork();

    __atomic_store_n(&in_fork, 1, __ATOMIC_RELEASE);
    wait_flag(&lock_held);
    const pid_t pid = real_fork();
    const int fork_errno = errno;
    __atomic_store_n(&fork_done, 1, __ATOMIC_RELEASE);
    if (pid == 0 && __atomic_load_n(&lock_held, __ATOMIC_ACQUIRE)) {
        const char *const marker = getenv("RSYSLOG_TEST_FORK_LOCK_MARKER");
        if (marker != NULL) {
            const int fd = open(marker, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
            if (fd != -1) close(fd);
        }
    }
    errno = fork_errno;
    return pid;
}
