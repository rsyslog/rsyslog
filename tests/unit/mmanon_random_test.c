/* SPDX-License-Identifier: Apache-2.0 */
/* Check complete 32-bit draws and worker-local state against a fixed
 * sequence. Interleaving a second worker must not advance the first. */
#include "../../plugins/mmanon/random32.h"
int main(void) {
    uint64_t a = 0, b = 0;
    return mmanonRandom32(&a) != 0xe220a839U || mmanonRandom32(&b) != 0xe220a839U ||
           mmanonRandom32(&a) != 0x6e789e6aU || mmanonRandom32(&a) != 0x06c45d18U;
}
