/* SPDX-License-Identifier: Apache-2.0 */

/* Copyright 2026 Rainer Gerhards and Adiscon GmbH.
 *
 * This file is part of the rsyslog runtime library.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *       http://www.apache.org/licenses/LICENSE-2.0
 *       -or-
 *       see COPYING.ASL20 in the source distribution
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

/**
 * @file gss_stream.h
 * @brief Per-connection state and operations for a Kerberos record stream.
 */
#ifndef INCLUDED_GSS_STREAM_H
#define INCLUDED_GSS_STREAM_H

#include <stddef.h>
#include <stdint.h>

#define GSS_STREAM_HANDSHAKE_LIMIT (1024U * 1024U)

typedef struct gss_stream gss_stream_t;
enum gss_stream_role { GSS_STREAM_INITIATOR, GSS_STREAM_ACCEPTOR };
enum gss_stream_result { GSS_STREAM_ERROR = -1, GSS_STREAM_OK, GSS_STREAM_AGAIN, GSS_STREAM_EOF };

/* Each stream borrows a connected socket. Serialize all access to a stream.
 * Default service is "host". Supply the target hostname for an initiator;
 * a NULL acceptor hostname uses the provider's host-based service matching.
 * A zero timeout disables deadlines. free() never closes or writes the fd. */
gss_stream_t *gss_stream_new(
    int fd, enum gss_stream_role role, const char *service, const char *host, int confidentiality, uint64_t timeout_ms);
void gss_stream_free(gss_stream_t *stream);
/* Supply four raw network-order header bytes consumed during protocol
 * selection. Returns 0 on success; returns -1 for NULL arguments, a stream
 * that is not an acceptor awaiting its first token, or a duplicate header.
 * This argument-validation failure does not set gss_stream_error(). */
int gss_stream_initial_header(gss_stream_t *stream, const unsigned char header[4]);

enum gss_stream_result gss_stream_handshake(gss_stream_t *stream);
/* Both calls advance an unfinished handshake. AGAIN consumes zero application
 * bytes. Retry a pending send with the same unconsumed plaintext prefix. OK
 * acknowledges exactly the prefix whose complete wrapped record was sent. */
enum gss_stream_result gss_stream_send(gss_stream_t *stream, const void *buf, size_t length, size_t *consumed);
enum gss_stream_result gss_stream_recv(gss_stream_t *stream, void *buf, size_t capacity, size_t *received);

/* After AGAIN poll for the requested event, bounded by timeout_ms (-1 means
 * no deadline). Drive the same operation on a timeout even without fd events.
 * Drain pending plaintext before sleeping. */
short gss_stream_events(const gss_stream_t *stream);
int gss_stream_timeout_ms(const gss_stream_t *stream);
size_t gss_stream_pending(const gss_stream_t *stream);
int gss_stream_last_confidential(const gss_stream_t *stream);
const char *gss_stream_error(const gss_stream_t *stream);

#endif
