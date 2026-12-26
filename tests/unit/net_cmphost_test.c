/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Copyright 2026 Rainer Gerhards and Adiscon GmbH.
 */

/* Verify netCmpHost(), which decides whether two datagrams came from the same
 * host. Link-local IPv6 addresses are unique per interface only, so equal
 * addresses with different scope ids must compare as different hosts, in a
 * consistent order. Ports must not matter, and the IPv4 and global IPv6
 * results must depend on the address alone. The sign of the return value is
 * the oracle; synthetic addresses avoid the need for two IPv6 interfaces.
 */
#include "config.h"

#include <arpa/inet.h>
#include <stdio.h>
#include <string.h>

#include "net_cmphost.h"

#define CHECK(cond)                                                                  \
    do {                                                                             \
        if (!(cond)) {                                                               \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                                \
        }                                                                            \
    } while (0)

static struct sockaddr_storage make_v4(const char *addr, unsigned short port) {
    struct sockaddr_storage ss;
    struct sockaddr_in *const in = (struct sockaddr_in *)&ss;

    memset(&ss, 0, sizeof(ss));
    in->sin_family = AF_INET;
    in->sin_port = htons(port);
    if (inet_pton(AF_INET, addr, &in->sin_addr) != 1) {
        fprintf(stderr, "invalid test address %s\n", addr);
    }
    return ss;
}

static struct sockaddr_storage make_v6(const char *addr, unsigned short port, uint32_t scope) {
    struct sockaddr_storage ss;
    struct sockaddr_in6 *const in = (struct sockaddr_in6 *)&ss;

    memset(&ss, 0, sizeof(ss));
    in->sin6_family = AF_INET6;
    in->sin6_port = htons(port);
    in->sin6_scope_id = scope;
    if (inet_pton(AF_INET6, addr, &in->sin6_addr) != 1) {
        fprintf(stderr, "invalid test address %s\n", addr);
    }
    return ss;
}

static int cmp(struct sockaddr_storage a, struct sockaddr_storage b) {
    return netCmpHost(&a, &b, sizeof(a));
}

int main(void) {
    /* link-local: the interface is part of the identity, the port is not */
    CHECK(cmp(make_v6("fe80::1", 514, 2), make_v6("fe80::1", 514, 3)) < 0);
    CHECK(cmp(make_v6("fe80::1", 514, 3), make_v6("fe80::1", 514, 2)) > 0);
    CHECK(cmp(make_v6("fe80::1", 514, 2), make_v6("fe80::1", 40000, 2)) == 0);

    /* a different address decides before the scope id is looked at */
    CHECK(cmp(make_v6("fe80::1", 514, 3), make_v6("fe80::2", 514, 2)) < 0);
    CHECK(cmp(make_v6("fe80::2", 514, 2), make_v6("fe80::1", 514, 3)) > 0);

    /* global IPv6 addresses carry scope id 0 */
    CHECK(cmp(make_v6("2001:db8::1", 514, 0), make_v6("2001:db8::1", 40000, 0)) == 0);
    CHECK(cmp(make_v6("2001:db8::1", 514, 0), make_v6("2001:db8::2", 514, 0)) < 0);

    /* IPv4: address only */
    CHECK(cmp(make_v4("192.0.2.1", 514), make_v4("192.0.2.1", 40000)) == 0);
    CHECK(cmp(make_v4("192.0.2.1", 514), make_v4("192.0.2.2", 514)) != 0);

    /* different families are never the same host */
    CHECK(cmp(make_v4("192.0.2.1", 514), make_v6("::ffff:192.0.2.1", 514, 0)) != 0);
    return 0;
}
