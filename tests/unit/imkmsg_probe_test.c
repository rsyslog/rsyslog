/* SPDX-License-Identifier: Apache-2.0 */
/* A startup overrun is recoverable just like a later read overrun.
 * Check every expected probe result and ensure access errors still fail.
 * Supplying errno directly avoids privileged access to a kernel device. */
#include "kmsg_probe.h"
int main(void) {
    if (!kmsgProbeReadable(EPIPE) || !kmsgProbeReadable(EINVAL) || !kmsgProbeReadable(EAGAIN) ||
        !kmsgProbeReadable(EWOULDBLOCK))
        return 1;
    return kmsgProbeReadable(EPERM) || kmsgProbeReadable(EACCES) || kmsgProbeReadable(EBADF);
}
