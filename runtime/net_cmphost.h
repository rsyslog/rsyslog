/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Copyright 2026 Rainer Gerhards and Adiscon GmbH.
 *
 * Comparison of the host part of two socket addresses. This is kept free of
 * runtime dependencies so that it can be unit-tested on its own.
 */
#ifndef INCLUDED_NET_CMPHOST_H
#define INCLUDED_NET_CMPHOST_H

#include <netinet/in.h>
#include <stdint.h>
#include <string.h>
#include <sys/socket.h>

/* check if two provided socket addresses point to the same host. Note that the
 * length of the sockets must be provided as third parameter. This is necessary to
 * compare non IPv4/v6 hosts, in which case we do a simple memory compare of the
 * address structure (in that case, the same host may not reliably be detected).
 * Note that we need to do the comparison not on the full structure, because it contains things
 * like the port, which we do not need to look at when thinking about hostnames. So we look
 * at the relevant fields, what means a somewhat more complicated processing.
 * Also note that we use a non-standard calling interface, as this is much more natural and
 * it looks extremely unlikely that we get an exception of any kind here. What we
 * return is mimiced after memcmp(), and as such useful for building binary trees
 * (the order relation may be a bit arbritrary, but at least it is consistent).
 * rgerhards, 2009-09-03
 */
static inline int netCmpHost(const struct sockaddr_storage *s1, const struct sockaddr_storage *s2, size_t socklen) {
    if (s1->ss_family != s2->ss_family) {
        return memcmp(s1, s2, socklen);
    }

    if (s1->ss_family == AF_INET) {
        const uint32_t addr1 = ((const struct sockaddr_in *)s1)->sin_addr.s_addr;
        const uint32_t addr2 = ((const struct sockaddr_in *)s2)->sin_addr.s_addr;
        return (addr1 == addr2) ? 0 : ((addr1 < addr2) ? -1 : 1);
    }

    if (s1->ss_family == AF_INET6) {
        const struct sockaddr_in6 *const in1 = (const struct sockaddr_in6 *)s1;
        const struct sockaddr_in6 *const in2 = (const struct sockaddr_in6 *)s2;
        /* IPv6 addresses are always 16 octets long. Link-local addresses are
         * unique per interface only, so the scope id is part of the sender's
         * identity.
         */
        const int ret = memcmp(in1->sin6_addr.s6_addr, in2->sin6_addr.s6_addr, 16);
        if (ret != 0) {
            return ret;
        }
        const uint32_t scope1 = in1->sin6_scope_id;
        const uint32_t scope2 = in2->sin6_scope_id;
        return (scope1 == scope2) ? 0 : ((scope1 < scope2) ? -1 : 1);
    }

    return memcmp(s1, s2, socklen);
}

#endif /* INCLUDED_NET_CMPHOST_H */
