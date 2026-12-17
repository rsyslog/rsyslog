/* SPDX-License-Identifier: Apache-2.0 */

/* keyed_hash.h
 * Internal keyed byte hash (SipHash-2-4), adapted from contrib/mmcount/mmcount.c.
 * The key is drawn once per process on first use, so hash values differ
 * between runs and cannot be predicted by whoever supplies the keys.
 * Each translation unit that includes this header owns its own key.
 *
 * Copyright 2026 Rainer Gerhards and Adiscon GmbH.
 *
 * This file is part of rsyslog.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *       http://www.apache.org/licenses/LICENSE-2.0
 *       -or-
 *       see COPYING.ASL20 in the source distribution
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
#ifndef RSYSLOG_KEYED_HASH_H
#define RSYSLOG_KEYED_HASH_H
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

static pthread_once_t rs_hash_once = PTHREAD_ONCE_INIT;
static uint64_t rs_hash_key[2];

static void rs_hash_init(void) {
    FILE *fp = fopen("/dev/urandom", "rb");
    if (fp != NULL) {
        size_t n = fread(rs_hash_key, 1, sizeof(rs_hash_key), fp);
        fclose(fp);
        if (n == sizeof(rs_hash_key)) return;
    }
    /* Best effort only on systems without an OS random device. */
    rs_hash_key[0] = (uint64_t)time(NULL) ^ (uintptr_t)rs_hash_key;
    rs_hash_key[1] = ((uint64_t)getpid() << 32) ^ (uint64_t)clock();
}

#define SIP_ROTL(x, b) (uint64_t)(((x) << (b)) | ((x) >> (64 - (b))))
#define SIP_ROUND              \
    do {                       \
        v0 += v1;              \
        v1 = SIP_ROTL(v1, 13); \
        v1 ^= v0;              \
        v0 = SIP_ROTL(v0, 32); \
        v2 += v3;              \
        v3 = SIP_ROTL(v3, 16); \
        v3 ^= v2;              \
        v0 += v3;              \
        v3 = SIP_ROTL(v3, 21); \
        v3 ^= v0;              \
        v2 += v1;              \
        v1 = SIP_ROTL(v1, 17); \
        v1 ^= v2;              \
        v2 = SIP_ROTL(v2, 32); \
    } while (0)

/* SipHash-2-4 (Aumasson/Bernstein) of a byte sequence, keyed with
 * rs_hash_key. Wraparound arithmetic is intended.
 */
#if defined(__clang__)
    #pragma GCC diagnostic ignored "-Wunknown-attributes"
#endif
static unsigned int
#if defined(__clang__)
    __attribute__((no_sanitize("unsigned-integer-overflow")))
#endif
    rs_hash_impl(const unsigned char *in, size_t len) {
    const unsigned char *const end = in + (len - (len % 8));
    uint64_t v0 = UINT64_C(0x736f6d6570736575) ^ rs_hash_key[0];
    uint64_t v1 = UINT64_C(0x646f72616e646f6d) ^ rs_hash_key[1];
    uint64_t v2 = UINT64_C(0x6c7967656e657261) ^ rs_hash_key[0];
    uint64_t v3 = UINT64_C(0x7465646279746573) ^ rs_hash_key[1];
    uint64_t m;
    uint64_t b = ((uint64_t)len) << 56;
    int i;

    for (; in != end; in += 8) {
        m = 0;
        for (i = 0; i < 8; ++i) m |= ((uint64_t)in[i]) << (8 * i);
        v3 ^= m;
        SIP_ROUND;
        SIP_ROUND;
        v0 ^= m;
    }
    for (i = 0; i < (int)(len % 8); ++i) b |= ((uint64_t)in[i]) << (8 * i);
    v3 ^= b;
    SIP_ROUND;
    SIP_ROUND;
    v0 ^= b;
    v2 ^= 0xff;
    SIP_ROUND;
    SIP_ROUND;
    SIP_ROUND;
    SIP_ROUND;
    b = v0 ^ v1 ^ v2 ^ v3;
    return (unsigned int)(b ^ (b >> 32));
}
#undef SIP_ROUND
#undef SIP_ROTL
static unsigned int rs_hash_bytes(const unsigned char *in, size_t len) {
    pthread_once(&rs_hash_once, rs_hash_init);
    return rs_hash_impl(in, len);
}
#endif
