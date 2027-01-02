/* SPDX-License-Identifier: Apache-2.0 */
/* Check resource backoff without consuming descriptors. A simulated clock
 * verifies that the retry is neither early nor repeated after a rearm. */
#include "../../plugins/imptcp/accept_retry.h"

int main(void) {
    time_t due = 17;
    if (!acceptNeedsBackoff(EMFILE) || !acceptNeedsBackoff(ENFILE) || !acceptNeedsBackoff(ENOMEM) ||
        !acceptNeedsBackoff(ENOBUFS) || acceptNeedsBackoff(EAGAIN) || acceptNeedsBackoff(EINTR))
        return 1;
    return acceptResumeDue(&due, 16) || !acceptResumeDue(&due, 17) || acceptResumeDue(&due, 18);
}
