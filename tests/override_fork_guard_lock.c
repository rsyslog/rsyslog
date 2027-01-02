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
#include <semaphore.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define WAIT_SECONDS 30

static int (*real_mutex_lock)(pthread_mutex_t *) = NULL;
static pid_t (*real_fork)(void) = NULL;
static pthread_t main_thread;
static int initialized = 0; /* set before any thread exists */
/* One-way flags: posted once and never left at zero again. */
static sem_t in_fork;
static sem_t lock_held;
static sem_t fork_done;

static void __attribute__((constructor)) init_overrides(void) {
    real_mutex_lock = (int (*)(pthread_mutex_t *))dlsym(RTLD_NEXT, "pthread_mutex_lock");
    real_fork = (pid_t(*)(void))dlsym(RTLD_NEXT, "fork");
    main_thread = pthread_self();
    sem_init(&in_fork, 0, 0);
    sem_init(&lock_held, 0, 0);
    sem_init(&fork_done, 0, 0);
    initialized = 1;
}

static int flag_is_set(sem_t *const flag) {
    int value = 0;
    return sem_getvalue(flag, &value) == 0 && value > 0;
}

static void wait_flag(sem_t *const flag) {
    struct timespec deadline;
    clock_gettime(CLOCK_REALTIME, &deadline);
    deadline.tv_sec += WAIT_SECONDS;
    int ret;
    do {
        ret = sem_timedwait(flag, &deadline);
    } while (ret != 0 && errno == EINTR);
    if (ret == 0) sem_post(flag); /* keep the flag set */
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
    const int is_guard = initialized && !flag_is_set(&fork_done) && !pthread_equal(pthread_self(), main_thread) &&
                         called_from_imdiag(__builtin_return_address(0));
    if (is_guard) wait_flag(&in_fork);
    const int ret = real_mutex_lock(mutex);
    if (is_guard && ret == 0) {
        sem_post(&lock_held);
        wait_flag(&fork_done);
    }
    return ret;
}

pid_t fork(void) {
    if (real_fork == NULL) {
        errno = ENOSYS;
        return -1;
    }
    if (flag_is_set(&fork_done)) return real_fork();

    sem_post(&in_fork);
    wait_flag(&lock_held);
    const pid_t pid = real_fork();
    const int fork_errno = errno;
    sem_post(&fork_done);
    if (pid == 0 && flag_is_set(&lock_held)) {
        const char *const marker = getenv("RSYSLOG_TEST_FORK_LOCK_MARKER");
        if (marker != NULL) {
            const int fd = open(marker, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
            if (fd != -1) close(fd);
        }
    }
    errno = fork_errno;
    return pid;
}
