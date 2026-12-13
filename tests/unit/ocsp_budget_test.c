/* SPDX-License-Identifier: Apache-2.0 */
/* A single deadline covers all addresses. Synthetic clock readings check
 * rollover, early failures and expiry without a timing-dependent network. */
#include "ocsp_budget.h"
int main(void) {
    const struct timespec end = {15, 100000000};
    if (ocsp_address_us(end, (struct timespec){10, 100000000}, 2) != 2500000) return 1;
    if (ocsp_address_us(end, (struct timespec){10, 900000000}, 1) != 4200000) return 2;
    if (ocsp_address_us(end, (struct timespec){14, 900000000}, 2) != 100000) return 3;
    if (ocsp_address_us(end, end, 1) != 0) return 4;
    if (ocsp_address_us(end, (struct timespec){16, 0}, 1) != 0) return 5;
    return 0;
}
