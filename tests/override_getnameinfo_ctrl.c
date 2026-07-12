/* SPDX-License-Identifier: Apache-2.0 */
/* LD_PRELOAD helper for the testbench: reverse resolution of any address
 * (NI_NAMEREQD) returns a host name that contains control characters, as
 * /etc/hosts entries, NSS modules or non-glibc resolvers can deliver. All
 * other lookups, notably NI_NUMERICHOST, go to the real getnameinfo().
 * Used by dnscache-ptr-control-chars.sh.
 */
#include "config.h"
#ifndef _GNU_SOURCE
    #define _GNU_SOURCE
#endif
#include <dlfcn.h>
#include <netdb.h>
#include <string.h>
#include <sys/socket.h>

#define FAKE_NAME "evil\033[31mred\rhost.example"

int getnameinfo(const struct sockaddr *sa,
                socklen_t salen,
                char *host,
                socklen_t hostlen,
                char *serv,
                socklen_t servlen,
                int flags) {
    static int (*real_getnameinfo)(const struct sockaddr *, socklen_t, char *, socklen_t, char *, socklen_t, int) =
        NULL;

    if ((flags & NI_NAMEREQD) && host != NULL && hostlen > sizeof(FAKE_NAME)) {
        memcpy(host, FAKE_NAME, sizeof(FAKE_NAME));
        if (serv != NULL && servlen > 0) serv[0] = '\0';
        return 0;
    }
    if (real_getnameinfo == NULL) {
        real_getnameinfo = (int (*)(const struct sockaddr *, socklen_t, char *, socklen_t, char *, socklen_t,
                                    int))dlsym(RTLD_NEXT, "getnameinfo");
        if (real_getnameinfo == NULL) return EAI_SYSTEM;
    }
    return real_getnameinfo(sa, salen, host, hostlen, serv, servlen, flags);
}

int nsgai_getnameinfo_ns(const char *ns,
                         const struct sockaddr *sa,
                         socklen_t salen,
                         char *host,
                         socklen_t hostlen,
                         char *serv,
                         socklen_t servlen,
                         int flags) {
    if (ns != NULL) return EAI_NONAME;
    return getnameinfo(sa, salen, host, hostlen, serv, servlen, flags);
}
