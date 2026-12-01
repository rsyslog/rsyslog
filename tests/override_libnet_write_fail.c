/* SPDX-License-Identifier: Apache-2.0 */
/* LD_PRELOAD test shim: every libnet_write() fails with EMSGSIZE so omudpspoof
 * error handling can be tested without raw sockets or root. */

#include <errno.h>

int libnet_write(void *handle __attribute__((unused))) {
    errno = EMSGSIZE;
    return -1;
}
