/* SPDX-License-Identifier: Apache-2.0 */
/* With no arguments, report whether the librelp backend selector is available.
 * With --preferred-backend, select a supported backend for the priority test. */

#include "config.h"

#include <stddef.h>

#if defined(HAVE_RELPENGINESETTLSLIBBYNAME)
    #include <librelp.h>
    #include <stdio.h>
    #include <string.h>

static void discard_debug(char *format __attribute__((unused)), ...) {}
#endif

int main(int argc __attribute__((unused)), char *argv[] __attribute__((unused))) {
#if defined(HAVE_RELPENGINESETTLSLIBBYNAME)
    if (argc == 1) return 0;
    if (argc != 2 || strcmp(argv[1], "--preferred-backend") != 0) return 2;

    relpEngine_t *engine;
    if (relpEngineConstruct(&engine) != RELP_RET_OK) return 2;
    relpEngineSetDbgprint(engine, discard_debug);

    const char *backend = "gnutls";
    relpRetVal result = relpEngineSetTLSLibByName(engine, backend);
    if (result == RELP_RET_NOT_SUPPORTED) {
        backend = "openssl";
        result = relpEngineSetTLSLibByName(engine, backend);
    }
    relpEngineDestruct(&engine);
    if (result != RELP_RET_OK) return 2;

    puts(backend);
    return 0;
#else
    return 1;
#endif
}
