/* SPDX-License-Identifier: Apache-2.0 */
/* A partially written request can restart from its first byte once.
 * Refuse a second restart and allow the next independent request. */
#include "../../plugins/mmexternal/write_progress.h"

int main(void) {
    struct writeProgress first = {.offset = 7};
    struct writeProgress next = {0};
    if (!restartRequest(&first) || first.offset != 0) return 1;
    first.offset = 9;
    if (restartRequest(&first)) return 1;
    return !restartRequest(&next);
}
