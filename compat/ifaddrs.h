/* SPDX-License-Identifier: Apache-2.0 */
#ifndef RSYSLOG_COMPAT_IFADDRS_H
#define RSYSLOG_COMPAT_IFADDRS_H

#include "config.h"

#ifndef HAVE_GETIFADDRS
    #include <stdint.h>
    #include <sys/socket.h>

    #ifdef __cplusplus
extern "C" {
    #endif

    /* AIX uses a distinct tag to avoid colliding with its system headers. */
    #ifdef _AIX
        #define RSYSLOG_IFADDRS_TAG ifaddrs_rsys
    #else
        #define RSYSLOG_IFADDRS_TAG ifaddrs
    #endif

struct RSYSLOG_IFADDRS_TAG {
    struct RSYSLOG_IFADDRS_TAG *ifa_next;
    char *ifa_name;
    uint64_t ifa_flags;
    struct sockaddr *ifa_addr;
    struct sockaddr *ifa_netmask;
    union {
        struct sockaddr *ifu_broadaddr;
        struct sockaddr *ifu_dstaddr;
    } ifa_ifu;
    void *ifa_data;
};

    #ifndef ifa_broadaddr
        #define ifa_broadaddr ifa_ifu.ifu_broadaddr
    #endif
    #ifndef ifa_dstaddr
        #define ifa_dstaddr ifa_ifu.ifu_dstaddr
    #endif

int getifaddrs(struct RSYSLOG_IFADDRS_TAG **ifap);
void freeifaddrs(struct RSYSLOG_IFADDRS_TAG *ifap);

    #ifdef __cplusplus
}
    #endif
#endif /* !HAVE_GETIFADDRS */
#endif /* RSYSLOG_COMPAT_IFADDRS_H */
