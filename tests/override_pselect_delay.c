/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Rainer Gerhards and Adiscon GmbH. */
/* Test fixture for internal-msg-mainloop-wakeup.sh.
 *
 * The main loop of rsyslogd processes the queued internal messages and then
 * sleeps in pselect(). This preload waits for one second before each
 * pselect() of the main thread, so that a message which is logged between
 * both steps always hits this short moment. A signal handler that runs
 * meanwhile does not shorten the wait. Worker threads are not delayed.
 *
 * An input thread sets its name via prctl() right before it sets its signal
 * mask. This call is delayed for four seconds, so that the thread still has the
 * mask it inherited when the message above is logged.
 */
#define _GNU_SOURCE

#include <dlfcn.h>
#include <errno.h>
#include <signal.h>
#include <stdarg.h>
#include <stddef.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/select.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

typedef int (*pselect_func_t)(int, fd_set *, fd_set *, fd_set *, const struct timespec *, const sigset_t *);

static void wait_seconds(const int seconds) {
    struct timespec delay = {seconds, 0};
    while (nanosleep(&delay, &delay) != 0 && errno == EINTR) {
    }
}

int prctl(int option, ...) {
    unsigned long arg[4];
    va_list ap;

    va_start(ap, option);
    for (int i = 0; i < 4; ++i) arg[i] = va_arg(ap, unsigned long);
    va_end(ap);
    if (option == PR_SET_NAME && strncmp((const char *)arg[0], "in:", 3) == 0) wait_seconds(4);
    return (int)syscall(SYS_prctl, option, arg[0], arg[1], arg[2], arg[3]);
}

int pselect(int nfds,
            fd_set *readfds,
            fd_set *writefds,
            fd_set *exceptfds,
            const struct timespec *timeout,
            const sigset_t *sigmask) {
    static pselect_func_t real_pselect = NULL;

    if (real_pselect == NULL) {
        real_pselect = (pselect_func_t)dlsym(RTLD_NEXT, "pselect");
        if (real_pselect == NULL) {
            errno = ENOSYS;
            return -1;
        }
    }
    if (syscall(SYS_gettid) == getpid()) wait_seconds(1);
    return real_pselect(nfds, readfds, writefds, exceptfds, timeout, sigmask);
}
