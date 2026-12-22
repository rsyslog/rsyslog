/* SPDX-License-Identifier: Apache-2.0 */
/*
 * This file is part of the rsyslog test suite.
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
/*
 * Verify runtime/keyed_hash.h, the string hash used by runtime/hashtable.c.
 *
 * 1. Concurrent first use: many threads hash the same input while the key is
 *    still uninitialized. All must see the same value, proving that the key
 *    is set exactly once before any hash is computed.
 * 2. Known answers: with the reference key 00..0f and message 00..len-1, the
 *    SipHash-2-4 reference outputs (Aumasson/Bernstein test vectors), folded
 *    to 32 bits as the header does, must match. Lengths cover the empty
 *    input, tails of 1 and 7 bytes, exact blocks and block plus tail.
 * Oracle: exact equality; any mismatch aborts with a message.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

#include "keyed_hash.h"

#define NTHREADS 16

static const unsigned char g_input[] = "concurrent-first-use";
static unsigned int g_results[NTHREADS];
/* start gate (no pthread_barrier: not available on macOS) */
static pthread_mutex_t g_gateMut = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_gateCond = PTHREAD_COND_INITIALIZER;
static int g_gateOpen = 0;

static void *hashWorker(void *arg) {
    const size_t idx = (size_t)(uintptr_t)arg;
    pthread_mutex_lock(&g_gateMut);
    while (!g_gateOpen) pthread_cond_wait(&g_gateCond, &g_gateMut);
    pthread_mutex_unlock(&g_gateMut);
    g_results[idx] = rs_hash_bytes(g_input, sizeof(g_input) - 1);
    return NULL;
}

static void testConcurrentFirstUse(void) {
    pthread_t thr[NTHREADS];
    for (size_t i = 0; i < NTHREADS; ++i) {
        if (pthread_create(&thr[i], NULL, hashWorker, (void *)(uintptr_t)i) != 0) {
            fprintf(stderr, "FAIL: pthread_create\n");
            exit(1);
        }
    }
    pthread_mutex_lock(&g_gateMut);
    g_gateOpen = 1;
    pthread_cond_broadcast(&g_gateCond);
    pthread_mutex_unlock(&g_gateMut);
    for (size_t i = 0; i < NTHREADS; ++i) pthread_join(thr[i], NULL);
    for (size_t i = 1; i < NTHREADS; ++i) {
        if (g_results[i] != g_results[0]) {
            fprintf(stderr, "FAIL: thread %zu saw 0x%08x, thread 0 saw 0x%08x\n", i, g_results[i], g_results[0]);
            exit(1);
        }
    }
    /* a later call must still agree: the key did not change after first use */
    if (rs_hash_bytes(g_input, sizeof(g_input) - 1) != g_results[0]) {
        fprintf(stderr, "FAIL: hash changed after first use\n");
        exit(1);
    }
}

static uint32_t fold(uint64_t h) {
    return (uint32_t)(h ^ (h >> 32));
}

static void testKnownAnswers(void) {
    static const struct {
        size_t len;
        uint64_t sip64;
    } vectors[] = {
        {0, UINT64_C(0x726fdb47dd0e0e31)},  {1, UINT64_C(0x74f839c593dc67fd)},  {7, UINT64_C(0xab0200f58b01d137)},
        {8, UINT64_C(0x93f5f5799a932462)},  {9, UINT64_C(0x9e0082df0ba9e4b0)},  {15, UINT64_C(0xa129ca6149be45e5)},
        {16, UINT64_C(0x3f2acc7f57c29bdb)}, {17, UINT64_C(0x699ae9f52cbe4794)}, {63, UINT64_C(0x958a324ceb064572)},
    };
    unsigned char msg[64];
    unsigned char key[16];

    for (size_t i = 0; i < sizeof(msg); ++i) msg[i] = (unsigned char)i;
    for (size_t i = 0; i < sizeof(key); ++i) key[i] = (unsigned char)i;
    /* the runtime key is already initialized by testConcurrentFirstUse();
     * replace it with the reference key (little-endian words) */
    rs_hash_key[0] = 0;
    rs_hash_key[1] = 0;
    for (int i = 7; i >= 0; --i) {
        rs_hash_key[0] = (rs_hash_key[0] << 8) | key[i];
        rs_hash_key[1] = (rs_hash_key[1] << 8) | key[8 + i];
    }

    for (size_t i = 0; i < sizeof(vectors) / sizeof(vectors[0]); ++i) {
        const unsigned int got = rs_hash_bytes(msg, vectors[i].len);
        if (got != fold(vectors[i].sip64)) {
            fprintf(stderr, "FAIL: len %zu: got 0x%08x, expected 0x%08x\n", vectors[i].len, got,
                    fold(vectors[i].sip64));
            exit(1);
        }
    }
}

int main(void) {
    testConcurrentFirstUse();
    testKnownAnswers();
    printf("keyed_hash: all checks passed\n");
    return 0;
}
