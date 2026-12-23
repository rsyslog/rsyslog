/* SPDX-License-Identifier: Apache-2.0 */

// we need this for dlsym(): #include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>


/* Return an empty name by default or read a temporary FQDN so HUP tests
 * can change the lookup result without modifying the system hostname. */
int gethostname(char *name, size_t len) {
    const char *path = getenv("RSYSLOG_TEST_HOSTNAME_FILE");
    if (path != NULL) {
        FILE *fp = fopen(path, "r");
        if (fp == NULL) return -1;
        const int ok = fgets(name, (int)len, fp) != NULL;
        fclose(fp);
        return ok ? 0 : -1;
    }
    *name = '\0';
    return 0;
}

static void __attribute__((constructor)) my_init(void) {
    /* we currently do not need this entry point, but keep it as
     * a "template". It can be used, e.g. to emit some diagnostic
     * information:
    printf("loaded\n");
     * or - more importantly - obtain a pointer to the overriden
     * API:
    orig_etry = dlsym(RTLD_NEXT, "original_entry_point");
    */
}
