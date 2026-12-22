/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include <stddef.h>

struct writeProgress {
    size_t offset;
    int restarted;
};

static inline int restartRequest(struct writeProgress *state) {
    if (state->restarted) return 0;
    state->restarted = 1;
    state->offset = 0;
    return 1;
}
