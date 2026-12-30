/* SPDX-License-Identifier: Apache-2.0 */
#ifndef IMFILE_MINUTE_H
#define IMFILE_MINUTE_H
#include <stdint.h>
#include <time.h>
typedef struct per_minute_rate_limit_s per_minute_rate_limit_t;

struct per_minute_rate_limit_s {
    uint64_t maxBytesPerMinute;
    uint32_t maxLinesPerMinute;
    uint64_t bytesThisMinute; /* bytes sent so far this minute */
    uint32_t linesThisMinute; /* lines sent to far this minute */
    time_t rateLimitingMinute; /* minute we are currently rate limiting for */
};

static inline void imfile_start_minute(per_minute_rate_limit_t *limits, time_t minute) {
    if (limits->rateLimitingMinute != minute) {
        limits->rateLimitingMinute = minute;
        limits->bytesThisMinute = 0;
        limits->linesThisMinute = 0;
    }
}
#endif
