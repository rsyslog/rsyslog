/* SPDX-License-Identifier: Apache-2.0 */
/* Configure-time probe for the testbench: exit 0 if librelp provides
 * relpEngineSetTLSLibByName(), 1 otherwise, so tests can skip cleanly. */

#include "config.h"

int main(int argc __attribute__((unused)), char *argv[] __attribute__((unused))) {
#if defined(HAVE_RELPENGINESETTLSLIBBYNAME)
    return 0;
#else
    return 1;
#endif
}
