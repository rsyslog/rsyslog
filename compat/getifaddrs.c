/* SPDX-License-Identifier: Apache-2.0 */
#include "config.h"

#ifndef HAVE_GETIFADDRS

    #include "ifaddrs.h"

    #include <errno.h>
    #include <limits.h>
    #include <net/if.h>
    #include <netinet/in.h>
    #include <stddef.h>
    #include <stdlib.h>
    #include <string.h>
    #include <sys/ioctl.h>
    #include <unistd.h>

    #ifdef _AIX
        #include <netinet/in6_var.h>
    #else
        #include <sys/sockio.h>
    #endif

typedef struct RSYSLOG_IFADDRS_TAG ifaddr_t;

/* Copy only the address family actually present in a kernel reply. */
static struct sockaddr *copy_address(const void *source, size_t available) {
    const struct sockaddr *address = source;
    size_t bytes;
    struct sockaddr *copy;

    if (available < sizeof(address->sa_family)) {
        errno = EINVAL;
        return NULL;
    }
    switch (address->sa_family) {
        case AF_INET:
            bytes = sizeof(struct sockaddr_in);
            break;
        case AF_INET6:
            bytes = sizeof(struct sockaddr_in6);
            break;
        default:
            errno = EAFNOSUPPORT;
            return NULL;
    }
    if (bytes > available) {
        errno = EINVAL;
        return NULL;
    }
    copy = malloc(bytes);
    if (copy != NULL) memcpy(copy, source, bytes);
    return copy;
}

static int copy_optional(struct sockaddr **destination, const void *source, size_t available) {
    *destination = copy_address(source, available);
    return *destination == NULL ? -1 : 0;
}

    #ifdef _AIX
/* AIX may leave sa_family unset in netmask, destination, and broadcast
 * replies; those addresses always belong to the queried interface family.
 */
static int copy_family(struct sockaddr **destination, struct sockaddr *source, size_t available, int family) {
    if (available < offsetof(struct sockaddr, sa_family) + sizeof(source->sa_family)) {
        errno = EINVAL;
        return -1;
    }
    source->sa_family = (sa_family_t)family;
    return copy_optional(destination, source, available);
}
    #endif

void freeifaddrs(ifaddr_t *entry) {
    while (entry != NULL) {
        ifaddr_t *next = entry->ifa_next;
        free(entry->ifa_name);
        free(entry->ifa_addr);
        free(entry->ifa_netmask);
        free(entry->ifa_dstaddr);
        free(entry);
        entry = next;
    }
}

static int append_address(ifaddr_t ***tail,
                          const char *name,
                          size_t name_capacity,
                          uint64_t flags,
                          const void *address,
                          size_t address_capacity,
                          ifaddr_t **created) {
    ifaddr_t *entry;
    const char *name_end = memchr(name, '\0', name_capacity);
    /* A name that fills the kernel field exactly carries no terminator. */
    size_t name_length = name_end == NULL ? name_capacity : (size_t)(name_end - name);

    entry = calloc(1, sizeof(*entry));
    if (entry == NULL) return -1;
    entry->ifa_name = malloc(name_length + 1);
    if (entry->ifa_name == NULL) goto fail;
    memcpy(entry->ifa_name, name, name_length);
    entry->ifa_name[name_length] = '\0';
    entry->ifa_addr = copy_address(address, address_capacity);
    if (entry->ifa_addr == NULL) goto fail;
    entry->ifa_flags = flags;
    **tail = entry;
    *tail = &entry->ifa_next;
    *created = entry;
    return 0;

fail: {
    int saved_errno = errno;
    freeifaddrs(entry);
    errno = saved_errno;
}
    return -1;
}

/* A full buffer may conceal an interface added during the ioctl. */
static int grow_buffer(void **buffer, size_t *capacity) {
    void *larger;
    if (*capacity > INT_MAX / 2) {
        errno = EOVERFLOW;
        return -1;
    }
    *capacity *= 2;
    larger = realloc(*buffer, *capacity);
    if (larger == NULL) return -1;
    *buffer = larger;
    return 0;
}

    #ifdef _AIX
static int enumerate_interfaces(int socket4, ifaddr_t ***tail) {
    char *buffer = NULL;
    size_t capacity = 4096;
    struct ifconf request;
    size_t offset;
    int result = -1;
        #ifdef SIOCGSIZIFCONF
    int needed = 0;

    /* Start with the size the kernel reports for the current list. */
    if (ioctl(socket4, SIOCGSIZIFCONF, &needed) == 0 && needed > 0 && (size_t)needed >= capacity) {
        if ((size_t)needed > INT_MAX / 2) {
            errno = EOVERFLOW;
            return -1;
        }
        capacity = (size_t)needed * 2;
    }
        #endif

    buffer = malloc(capacity);
    if (buffer == NULL) return -1;
    for (;;) {
        memset(&request, 0, sizeof(request));
        request.ifc_buf = buffer;
        request.ifc_len = (int)capacity;
        if (ioctl(socket4, SIOCGIFCONF, &request) < 0) goto done;
        if (request.ifc_len < 0 || (size_t)request.ifc_len > capacity) {
            errno = EINVAL;
            goto done;
        }
        /* AIX records are variable length (sa_len up to 255 bytes), so stop
         * only when the spare space exceeds the largest possible record.
         */
        if ((size_t)request.ifc_len + IFNAMSIZ + UCHAR_MAX < capacity) break;
        if (grow_buffer((void **)&buffer, &capacity) < 0) goto done;
    }

    offset = 0;
    while (offset < (size_t)request.ifc_len) {
        struct ifreq *item = (struct ifreq *)(buffer + offset);
        struct ifreq query;
        struct in6_ifreq query6;
        ifaddr_t *entry;
        size_t fixed = offsetof(struct ifreq, ifr_addr);
        size_t record;
        int family;
        int fd;

        if ((size_t)request.ifc_len - offset < sizeof(struct ifreq)) {
            errno = EINVAL;
            goto done;
        }
        record = sizeof(struct ifreq);
        if (item->ifr_addr.sa_len > sizeof(item->ifr_ifru)) record += item->ifr_addr.sa_len - sizeof(item->ifr_ifru);
        if (record > (size_t)request.ifc_len - offset) {
            errno = EINVAL;
            goto done;
        }
        offset += record;
        family = item->ifr_addr.sa_family;
        if (family != AF_INET && family != AF_INET6) continue;

        memset(&query, 0, sizeof(query));
        memset(&query6, 0, sizeof(query6));
        memcpy(query.ifr_name, item->ifr_name, sizeof(query.ifr_name));
        memcpy(query6.ifr_name, item->ifr_name, sizeof(query6.ifr_name));
        fd = socket(family, SOCK_DGRAM, 0);
        if (fd < 0) goto done;
        if (ioctl(fd, SIOCGIFFLAGS, &query) < 0) {
            int saved_errno = errno;
            close(fd);
            if (saved_errno == ENXIO) continue;
            errno = saved_errno;
            goto done;
        }
        if (!(query.ifr_flags & IFF_UP)) {
            close(fd);
            continue;
        }
        if (append_address(tail, item->ifr_name, sizeof(item->ifr_name), query.ifr_flags, &item->ifr_addr,
                           record - fixed, &entry) < 0) {
            close(fd);
            goto done;
        }
        if (family == AF_INET) {
            if (ioctl(fd, SIOCGIFNETMASK, &query) == 0 &&
                copy_family(&entry->ifa_netmask, &query.ifr_addr, sizeof(query.ifr_ifru), AF_INET) < 0) {
                close(fd);
                goto done;
            }
        } else {
            if (ioctl(fd, SIOCGIFNETMASK6, &query6) == 0 &&
                copy_family(&entry->ifa_netmask, (struct sockaddr *)&query6.ifr_Addr, sizeof(query6.ifr_Addr),
                            AF_INET6) < 0) {
                close(fd);
                goto done;
            }
        }
        if (entry->ifa_flags & IFF_POINTOPOINT) {
            if (family == AF_INET) {
                if (ioctl(fd, SIOCGIFDSTADDR, &query) == 0 &&
                    copy_family(&entry->ifa_dstaddr, &query.ifr_addr, sizeof(query.ifr_ifru), AF_INET) < 0) {
                    close(fd);
                    goto done;
                }
            } else {
                if (ioctl(fd, SIOCGIFDSTADDR6, &query6) == 0 &&
                    copy_family(&entry->ifa_dstaddr, (struct sockaddr *)&query6.ifr_Addr, sizeof(query6.ifr_Addr),
                                AF_INET6) < 0) {
                    close(fd);
                    goto done;
                }
            }
        } else if (family == AF_INET && (entry->ifa_flags & IFF_BROADCAST)) {
            if (ioctl(fd, SIOCGIFBRDADDR, &query) == 0 &&
                copy_family(&entry->ifa_broadaddr, &query.ifr_addr, sizeof(query.ifr_ifru), AF_INET) < 0) {
                close(fd);
                goto done;
            }
        }
        close(fd);
    }
    result = 0;

done: {
    int saved_errno = errno;
    free(buffer);
    errno = saved_errno;
}
    return result;
}
    #else
static int enumerate_interfaces(int socket4, ifaddr_t ***tail) {
    struct lifconf request;
    struct lifreq *buffer = NULL;
    size_t capacity = 4096;
    int result = -1;

    buffer = malloc(capacity);
    if (buffer == NULL) return -1;
    for (;;) {
        memset(&request, 0, sizeof(request));
        request.lifc_family = AF_UNSPEC;
        request.lifc_len = (int)capacity;
        request.lifc_buf = (char *)buffer;
        if (ioctl(socket4, SIOCGLIFCONF, &request) < 0) goto done;
        if (request.lifc_len < 0 || (size_t)request.lifc_len > capacity ||
            request.lifc_len % sizeof(struct lifreq) != 0) {
            errno = EINVAL;
            goto done;
        }
        if ((size_t)request.lifc_len + sizeof(struct lifreq) < capacity) break;
        if (grow_buffer((void **)&buffer, &capacity) < 0) goto done;
    }

    for (size_t i = 0; i < (size_t)request.lifc_len / sizeof(struct lifreq); ++i) {
        struct lifreq query;
        ifaddr_t *entry;
        int family = buffer[i].lifr_addr.ss_family;
        int fd;
        char *alias;

        if (family != AF_INET && family != AF_INET6) continue;
        fd = socket(family, SOCK_DGRAM, 0);
        if (fd < 0) goto done;
        memset(&query, 0, sizeof(query));
        memcpy(query.lifr_name, buffer[i].lifr_name, sizeof(query.lifr_name));
        if (ioctl(fd, SIOCGLIFFLAGS, &query) < 0) {
            int saved_errno = errno;
            close(fd);
            if (saved_errno == ENXIO) continue;
            errno = saved_errno;
            goto done;
        }
        if (!(query.lifr_flags & IFF_UP)) {
            close(fd);
            continue;
        }
        if (append_address(tail, buffer[i].lifr_name, sizeof(buffer[i].lifr_name), query.lifr_flags,
                           &buffer[i].lifr_addr, sizeof(buffer[i].lifr_addr), &entry) < 0) {
            close(fd);
            goto done;
        }
        alias = strchr(entry->ifa_name, ':');
        if (alias != NULL) *alias = '\0';
        if (ioctl(fd, SIOCGLIFNETMASK, &query) == 0 &&
            copy_optional(&entry->ifa_netmask, &query.lifr_addr, sizeof(query.lifr_addr)) < 0) {
            close(fd);
            goto done;
        }
        if (entry->ifa_flags & IFF_POINTOPOINT) {
            if (ioctl(fd, SIOCGLIFDSTADDR, &query) == 0 &&
                copy_optional(&entry->ifa_dstaddr, &query.lifr_addr, sizeof(query.lifr_addr)) < 0) {
                close(fd);
                goto done;
            }
        } else if (entry->ifa_flags & IFF_BROADCAST) {
            if (ioctl(fd, SIOCGLIFBRDADDR, &query) == 0 &&
                copy_optional(&entry->ifa_broadaddr, &query.lifr_addr, sizeof(query.lifr_addr)) < 0) {
                close(fd);
                goto done;
            }
        }
        close(fd);
    }
    result = 0;

done: {
    int saved_errno = errno;
    free(buffer);
    errno = saved_errno;
}
    return result;
}
    #endif

int getifaddrs(ifaddr_t **ifap) {
    ifaddr_t **tail;
    int socket4;
    int result;
    int saved_errno;

    if (ifap == NULL) {
        errno = EINVAL;
        return -1;
    }
    *ifap = NULL;
    socket4 = socket(AF_INET, SOCK_DGRAM, 0);
    if (socket4 < 0) return -1;
    tail = ifap;
    result = enumerate_interfaces(socket4, &tail);
    saved_errno = errno;
    close(socket4);
    if (result < 0) {
        freeifaddrs(*ifap);
        *ifap = NULL;
        errno = saved_errno;
    }
    return result;
}
#endif /* !HAVE_GETIFADDRS */
