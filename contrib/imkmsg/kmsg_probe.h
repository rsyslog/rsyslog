/* SPDX-License-Identifier: Apache-2.0 */
#ifndef INCLUDED_IMKMSG_PROBE_H
#define INCLUDED_IMKMSG_PROBE_H
#include <errno.h>

/* The zero-length probe can encounter an empty ring, an undersized
 * buffer or a cursor that the ring has already advanced past. */
static inline int kmsgProbeReadable(const int err) {
    return err == EINVAL || err == EAGAIN || err == EWOULDBLOCK || err == EPIPE;
}
#endif
