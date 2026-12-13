/* SPDX-License-Identifier: Apache-2.0 */
#ifndef RSYSLOG_OCSP_BUDGET_H
#define RSYSLOG_OCSP_BUDGET_H
#include <time.h>
#include <stdint.h>
#include <stddef.h>

/* Divide the remaining connect budget among addresses still to try.
 * Recompute from the original deadline so early failures return unused time. */
static inline int64_t ocsp_address_us(struct timespec deadline, struct timespec now, size_t count) {
    if (!count || now.tv_sec > deadline.tv_sec) return 0;
    int64_t ns = (int64_t)(deadline.tv_sec - now.tv_sec) * 1000000000 + deadline.tv_nsec - now.tv_nsec;
    return ns > 0 ? ns / 1000 / (int64_t)count : 0;
}
#endif
