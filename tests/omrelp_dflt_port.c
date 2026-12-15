/* SPDX-License-Identifier: Apache-2.0 */
/* Test helper: prints librelp's default RELP port (RELP_DFLT_PT) so tests can
 * compare it with what omrelp/imrelp actually use. Deterministic, no I/O. */

#include "config.h"
#include <stdio.h>

int main(int __attribute__((unused)) argc, char* __attribute__((unused)) argv[]) {
    printf("%s", RELP_DFLT_PT);
    return 0;
}
