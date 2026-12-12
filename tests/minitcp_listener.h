/* SPDX-License-Identifier: Apache-2.0 */
#ifndef MINITCP_LISTENER_H_INCLUDED
#define MINITCP_LISTENER_H_INCLUDED

/* NULL ip requests a dual-stack wildcard with an IPv4 fallback. Otherwise ip
 * is an IPv4 address. Returns a bound (not listening) descriptor, sets *port
 * to its actual port, and leaves ownership to the caller; -1 signals error. */
int minitcp_listener_open(const char *ip, int *port, int exclusive, int reuse_port, int receive_buffer, int retries);
/* Atomically publish the selected port after the caller has started listening. */
int minitcp_listener_publish(const char *path, int port);

#endif
