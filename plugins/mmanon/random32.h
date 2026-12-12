/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include <stdint.h>

/* SplitMix64. The odd increment visits every state and each mixing step
 * is reversible, so all 32-bit outputs occur over a full period. */
#if defined(__clang__)
/* the wrap-around is intended */
__attribute__((no_sanitize("unsigned-integer-overflow")))
#endif
static inline uint32_t
mmanonRandom32(uint64_t *state) {
    uint64_t value = (*state += UINT64_C(0x9e3779b97f4a7c15));
    value = (value ^ (value >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    value = (value ^ (value >> 27)) * UINT64_C(0x94d049bb133111eb);
    return (uint32_t)((value ^ (value >> 31)) >> 32);
}
