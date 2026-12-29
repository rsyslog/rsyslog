/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include <errno.h>
#include <time.h>

static inline int acceptNeedsBackoff(int error) {
    return error == EMFILE || error == ENFILE || error == ENOBUFS || error == ENOMEM;
}

/* Once a listener is paused, at most one rearm can claim the deadline. */
static inline int acceptResumeDue(time_t *deadline, time_t now) {
    if (*deadline == 0 || *deadline > now) return 0;
    *deadline = 0;
    return 1;
}
