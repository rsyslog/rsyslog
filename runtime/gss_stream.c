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
 * @file gss_stream.c
 * @brief Incremental RFC 2744 GSSAPI record transport using the Kerberos mechanism from RFC 4121.
 */
#ifdef HAVE_CONFIG_H
    #include "config.h"
#endif
#include "gss_stream.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <gssapi/gssapi.h>
#include <limits.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <time.h>

#define SEND_PLAIN_LIMIT (64U * 1024U)
/* Legacy imgssapi accepts one wrapped plaintext record up to tcpsrv's
 * 128 KiB receive buffer. Larger syslog frames can span multiple records. */
#define RECV_PLAIN_LIMIT (128U * 1024U)
#define WRAP_OVERHEAD (64U * 1024U)

static gss_OID_desc kerberos = {9, (void *)"\x2a\x86\x48\x86\xf7\x12\x01\x02\x02"};

enum negotiation { FIRST, READ_TOKEN, WRITE_TOKEN, ESTABLISHED };

struct gss_stream {
    int fd;
    enum gss_stream_role role;
    enum negotiation state;
    int complete;
    int initial_header_allowed;
    OM_uint32 failure_major, failure_minor;
    int confidentiality;
    int last_confidential;
    uint64_t timeout;
    int64_t read_until, write_until;
    short events;
    char error[256];

    char *service_name;
    gss_name_t name;
    gss_cred_id_t cred;
    gss_ctx_id_t context;
    /* Inbound framing storage is malloc-owned. Provider output buffers are
     * released with gss_release_buffer, including zero-length outputs. */
    uint32_t in_header, out_header;
    size_t in_header_used, in_used, out_used;
    gss_buffer_desc in, out, plain;
    size_t plain_used, pending_send;
};

static int64_t monotonic_ms(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) < 0) return -1;
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static enum gss_stream_result fail(gss_stream_t *s, const char *why) {
    snprintf(s->error, sizeof(s->error), "%s", why);
    return GSS_STREAM_ERROR;
}

static enum gss_stream_result fail_gss(gss_stream_t *s, const char *op, OM_uint32 major, OM_uint32 minor) {
    OM_uint32 discard, cursor = 0;
    gss_buffer_desc msg = GSS_C_EMPTY_BUFFER;
    const OM_uint32 status = gss_display_status(&discard, minor, GSS_C_MECH_CODE, &kerberos, &cursor, &msg);
    snprintf(s->error, sizeof(s->error), "%s: GSS %lu/%lu %.*s", op, (unsigned long)major, (unsigned long)minor,
             status == GSS_S_COMPLETE && msg.length < 190 ? (int)msg.length : 0, msg.value ? (char *)msg.value : "");
    gss_release_buffer(&discard, &msg);
    return GSS_STREAM_ERROR;
}

static enum gss_stream_result arm(gss_stream_t *s, int64_t *deadline) {
    if (s->timeout && !*deadline) {
        const int64_t now = monotonic_ms();
        if (now < 0) return fail(s, "cannot read monotonic clock");
        *deadline = s->timeout > (uint64_t)(INT64_MAX - now) ? INT64_MAX : now + (int64_t)s->timeout;
    }
    return GSS_STREAM_OK;
}

int gss_stream_timeout_ms(const gss_stream_t *s) {
    int64_t now, deadline = s->read_until;
    if (!deadline || (s->write_until && s->write_until < deadline)) deadline = s->write_until;
    if (!deadline) return -1;
    now = monotonic_ms();
    if (now < 0 || deadline <= now) return 0;
    return deadline - now > INT_MAX ? INT_MAX : (int)(deadline - now);
}

static enum gss_stream_result check(gss_stream_t *s) {
    if (s->error[0]) return GSS_STREAM_ERROR;
    if (gss_stream_timeout_ms(s) == 0) return fail(s, "GSS token I/O deadline expired");
    return GSS_STREAM_OK;
}

short gss_stream_events(const gss_stream_t *s) {
    return s->events;
}
size_t gss_stream_pending(const gss_stream_t *s) {
    return s->plain.length - s->plain_used;
}
int gss_stream_last_confidential(const gss_stream_t *s) {
    return s->last_confidential;
}
const char *gss_stream_error(const gss_stream_t *s) {
    return s->error;
}

gss_stream_t *gss_stream_new(int fd,
                             enum gss_stream_role role,
                             const char *service,
                             const char *host,
                             int confidentiality,
                             uint64_t timeout_ms) {
    size_t service_len, host_len;
    gss_stream_t *s;
#ifndef MSG_DONTWAIT
    int flags;
#endif
#if !defined(MSG_NOSIGNAL) && defined(SO_NOSIGPIPE)
    const int on = 1;
#endif
    if (fd < 0 || (role != GSS_STREAM_INITIATOR && role != GSS_STREAM_ACCEPTOR) ||
        (role == GSS_STREAM_INITIATOR && (!host || !*host))) {
        errno = EINVAL;
        return NULL;
    }
#ifndef MSG_DONTWAIT
    flags = fcntl(fd, F_GETFL);
    if (flags == -1) return NULL;
    if (!(flags & O_NONBLOCK)) {
        errno = EINVAL;
        return NULL;
    }
#endif
#if !defined(MSG_NOSIGNAL) && defined(SO_NOSIGPIPE)
    if (setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on)) < 0) return NULL;
#endif
    if (!service || !*service) service = "host";
    if (host && !*host) host = NULL;
    service_len = strlen(service);
    host_len = host ? strlen(host) : 0;
    if (service_len > SIZE_MAX - host_len - 2) {
        errno = EOVERFLOW;
        return NULL;
    }
    s = calloc(1, sizeof(*s));
    if (!s) return NULL;
    s->service_name = malloc(service_len + host_len + 2);
    if (!s->service_name) {
        free(s);
        return NULL;
    }
    snprintf(s->service_name, service_len + host_len + 2, "%s%s%s", service, host ? "@" : "", host ? host : "");
    s->fd = fd;
    s->role = role;
    s->initial_header_allowed = role == GSS_STREAM_ACCEPTOR;
    s->last_confidential = -1;
    s->confidentiality = !!confidentiality;
    s->timeout = timeout_ms;
    s->state = role == GSS_STREAM_ACCEPTOR ? READ_TOKEN : FIRST;
    s->events = role == GSS_STREAM_ACCEPTOR ? POLLIN : POLLOUT;
    if (role == GSS_STREAM_ACCEPTOR && arm(s, &s->read_until) != GSS_STREAM_OK) {
        gss_stream_free(s);
        return NULL;
    }
    return s;
}

void gss_stream_free(gss_stream_t *s) {
    OM_uint32 discard;
    if (!s) return;
    if (s->context != GSS_C_NO_CONTEXT) gss_delete_sec_context(&discard, &s->context, GSS_C_NO_BUFFER);
    if (s->cred != GSS_C_NO_CREDENTIAL) gss_release_cred(&discard, &s->cred);
    if (s->name != GSS_C_NO_NAME) gss_release_name(&discard, &s->name);
    gss_release_buffer(&discard, &s->out);
    gss_release_buffer(&discard, &s->plain);
    free(s->in.value);
    free(s->service_name);
    free(s);
}

int gss_stream_initial_header(gss_stream_t *s, const unsigned char header[4]) {
    if (s == NULL || header == NULL || s->role != GSS_STREAM_ACCEPTOR || s->state != READ_TOKEN ||
        !s->initial_header_allowed || s->in_header_used)
        return -1;
    memcpy(&s->in_header, header, sizeof(s->in_header));
    s->in_header_used = sizeof(s->in_header);
    s->initial_header_allowed = 0;
    return 0;
}

static enum gss_stream_result credentials(gss_stream_t *s) {
    OM_uint32 minor;
    gss_buffer_desc text = {strlen(s->service_name), s->service_name};
    gss_OID_set_desc mechanisms = {1, &kerberos};
    const int initiate = s->role == GSS_STREAM_INITIATOR;
    OM_uint32 major = gss_import_name(&minor, &text, GSS_C_NT_HOSTBASED_SERVICE, &s->name);
    if (major != GSS_S_COMPLETE) return fail_gss(s, "gss_import_name", major, minor);
    major = gss_acquire_cred(&minor, initiate ? GSS_C_NO_NAME : s->name, GSS_C_INDEFINITE, &mechanisms,
                             initiate ? GSS_C_INITIATE : GSS_C_ACCEPT, &s->cred, NULL, NULL);
    if (major != GSS_S_COMPLETE) return fail_gss(s, "gss_acquire_cred", major, minor);
    return GSS_STREAM_OK;
}

static int would_block(int err) {
#if EWOULDBLOCK != EAGAIN
    if (err == EWOULDBLOCK) return 1;
#endif
    return err == EAGAIN;
}

static void release_token(gss_buffer_t buf) {
    OM_uint32 discard;
    gss_release_buffer(&discard, buf);
    /* RFC 2744 only requires the provider to clear the length. */
    buf->value = NULL;
}

/* Return only with a full record or a poll/terminal result. Header and body
 * share one absolute deadline. An established idle connection has no timer
 * until its first header byte arrives. */
static enum gss_stream_result read_record(gss_stream_t *s, size_t limit) {
    int flags = 0;
    s->events = POLLIN;
#ifdef MSG_DONTWAIT
    flags |= MSG_DONTWAIT;
#endif
    for (;;) {
        void *dest;
        size_t remain;
        ssize_t n;
        const int header = s->in_header_used < sizeof(s->in_header);
        if (check(s) != GSS_STREAM_OK) return GSS_STREAM_ERROR;
        if (!header && !s->in.value) {
            s->in.length = ntohl(s->in_header);
            if (!s->in.length || s->in.length > limit) return fail(s, "invalid GSS token length");
            s->in.value = malloc(s->in.length);
            if (!s->in.value) return fail(s, "cannot allocate GSS token");
        }
        dest = header ? (char *)&s->in_header + s->in_header_used : (char *)s->in.value + s->in_used;
        remain = header ? sizeof(s->in_header) - s->in_header_used : s->in.length - s->in_used;
        n = recv(s->fd, dest, remain, flags);
        if (n < 0) {
            if (errno == EINTR) continue;
            if (would_block(errno)) return GSS_STREAM_AGAIN;
            return fail(s, strerror(errno));
        }
        if (!n) {
            if (s->in_header_used || s->state != ESTABLISHED) return fail(s, "peer closed during GSS token exchange");
            return GSS_STREAM_EOF;
        }
        if (header) {
            s->initial_header_allowed = 0;
            if (arm(s, &s->read_until) != GSS_STREAM_OK) return GSS_STREAM_ERROR;
            s->in_header_used += (size_t)n;
        } else {
            s->in_used += (size_t)n;
            if (s->in_used == s->in.length) {
                s->read_until = 0;
                return GSS_STREAM_OK;
            }
        }
    }
}

static void clear_input(gss_stream_t *s) {
    free(s->in.value);
    s->in.value = NULL;
    s->in.length = s->in_header_used = s->in_used = 0;
}

static enum gss_stream_result queue_record(gss_stream_t *s, size_t limit) {
    if (!s->out.length || s->out.length > limit) return fail(s, "provider produced invalid GSS token length");
    s->out_header = htonl((uint32_t)s->out.length);
    s->out_used = 0;
    s->events = POLLOUT;
    return arm(s, &s->write_until);
}

static enum gss_stream_result write_record(gss_stream_t *s) {
    const size_t total = sizeof(s->out_header) + s->out.length;
    int flags = 0;
    s->events = POLLOUT;
#ifdef MSG_DONTWAIT
    flags |= MSG_DONTWAIT;
#endif
#ifdef MSG_NOSIGNAL
    flags |= MSG_NOSIGNAL;
#endif
    while (s->out_used < total) {
        struct msghdr msg = {0};
        struct iovec pieces[2];
        size_t body_used = 0;
        ssize_t n;
        if (check(s) != GSS_STREAM_OK) return GSS_STREAM_ERROR;
        msg.msg_iov = pieces;
        if (s->out_used < sizeof(s->out_header)) {
            pieces[0].iov_base = (char *)&s->out_header + s->out_used;
            pieces[0].iov_len = sizeof(s->out_header) - s->out_used;
            msg.msg_iovlen++;
        } else {
            body_used = s->out_used - sizeof(s->out_header);
        }
        pieces[msg.msg_iovlen].iov_base = (char *)s->out.value + body_used;
        pieces[msg.msg_iovlen].iov_len = s->out.length - body_used;
        msg.msg_iovlen++;
        n = sendmsg(s->fd, &msg, flags);
        if (n < 0) {
            if (errno == EINTR) continue;
            if (would_block(errno)) return GSS_STREAM_AGAIN;
            return fail(s, strerror(errno));
        }
        if (!n) return fail(s, "GSS socket write made no progress");
        s->out_used += (size_t)n;
    }
    release_token(&s->out);
    s->write_until = 0;
    return GSS_STREAM_OK;
}

static enum gss_stream_result negotiate(gss_stream_t *s) {
    const OM_uint32 required = GSS_C_MUTUAL_FLAG | GSS_C_INTEG_FLAG | (s->confidentiality ? GSS_C_CONF_FLAG : 0);
    OM_uint32 major, minor, flags = 0;
    if (s->cred == GSS_C_NO_CREDENTIAL && credentials(s) != GSS_STREAM_OK) return GSS_STREAM_ERROR;
    if (s->role == GSS_STREAM_INITIATOR) {
        major = gss_init_sec_context(&minor, s->cred, &s->context, s->name, &kerberos,
                                     required | GSS_C_REPLAY_FLAG | GSS_C_SEQUENCE_FLAG, 0, GSS_C_NO_CHANNEL_BINDINGS,
                                     s->in.value ? &s->in : GSS_C_NO_BUFFER, NULL, &s->out, &flags, NULL);
    } else {
        major = gss_accept_sec_context(&minor, &s->context, s->cred, &s->in, GSS_C_NO_CHANNEL_BINDINGS, NULL, NULL,
                                       &s->out, &flags, NULL, NULL);
    }
    clear_input(s);
    if (major != GSS_S_COMPLETE && major != GSS_S_CONTINUE_NEEDED) {
        if (!s->out.length) return fail_gss(s, "GSS negotiation", major, minor);
        /* Some mechanisms return a final error token for the peer. Keep the
         * error until that token has been sent, including partial writes. */
        s->failure_major = major;
        s->failure_minor = minor;
    }
    s->complete = major == GSS_S_COMPLETE;
    if (s->complete && (flags & required) != required) return fail(s, "GSS context lacks required protection");
    if (s->out.length) {
        s->state = WRITE_TOKEN;
        return queue_record(s, GSS_STREAM_HANDSHAKE_LIMIT);
    }
    release_token(&s->out);
    s->state = s->complete ? ESTABLISHED : READ_TOKEN;
    return s->complete ? GSS_STREAM_OK : arm(s, &s->read_until);
}

enum gss_stream_result gss_stream_handshake(gss_stream_t *s) {
    if (check(s) != GSS_STREAM_OK) return GSS_STREAM_ERROR;
    while (s->state != ESTABLISHED) {
        enum gss_stream_result rc;
        if (s->state == WRITE_TOKEN) {
            rc = write_record(s);
            if (rc != GSS_STREAM_OK) return rc;
            if (s->failure_major) return fail_gss(s, "GSS negotiation", s->failure_major, s->failure_minor);
            s->state = s->complete ? ESTABLISHED : READ_TOKEN;
            if (!s->complete && arm(s, &s->read_until) != GSS_STREAM_OK) return GSS_STREAM_ERROR;
        } else {
            if (s->state == READ_TOKEN) {
                rc = read_record(s, GSS_STREAM_HANDSHAKE_LIMIT);
                if (rc != GSS_STREAM_OK) return rc;
            }
            rc = negotiate(s);
            if (rc != GSS_STREAM_OK) return rc;
        }
    }
    return GSS_STREAM_OK;
}

enum gss_stream_result gss_stream_send(gss_stream_t *s, const void *buf, size_t length, size_t *consumed) {
    enum gss_stream_result rc;
    *consumed = 0;
    rc = gss_stream_handshake(s);
    if (rc != GSS_STREAM_OK) return rc;
    if (!s->pending_send) {
        gss_buffer_desc clear = {length > SEND_PLAIN_LIMIT ? SEND_PLAIN_LIMIT : length, (void *)buf};
        OM_uint32 minor;
        int conf = 0;
        OM_uint32 major;
        if (!length) return GSS_STREAM_OK;
        major = gss_wrap(&minor, s->context, s->confidentiality, GSS_C_QOP_DEFAULT, &clear, &conf, &s->out);
        if (major != GSS_S_COMPLETE) return fail_gss(s, "gss_wrap", major, minor);
        if (!!conf != s->confidentiality) return fail(s, "GSS provider changed requested message protection");
        s->last_confidential = !!conf;
        rc = queue_record(s, SEND_PLAIN_LIMIT + WRAP_OVERHEAD);
        if (rc != GSS_STREAM_OK) return rc;
        s->pending_send = clear.length;
    }
    if (length < s->pending_send) return fail(s, "pending GSS send requires original plaintext prefix");
    rc = write_record(s);
    if (rc != GSS_STREAM_OK) return rc;
    *consumed = s->pending_send;
    s->pending_send = 0;
    return GSS_STREAM_OK;
}

enum gss_stream_result gss_stream_recv(gss_stream_t *s, void *buf, size_t capacity, size_t *received) {
    enum gss_stream_result rc;
    size_t available;
    *received = 0;
    rc = gss_stream_handshake(s);
    if (rc != GSS_STREAM_OK || !capacity) return rc;
    while (s->plain.value == NULL) {
        int conf = 0;
        OM_uint32 minor, major;
        rc = read_record(s, RECV_PLAIN_LIMIT + WRAP_OVERHEAD);
        if (rc != GSS_STREAM_OK) return rc;
        major = gss_unwrap(&minor, s->context, &s->in, &s->plain, &conf, NULL);
        clear_input(s);
        if (major != GSS_S_COMPLETE) return fail_gss(s, "gss_unwrap", major, minor);
        if (s->confidentiality && !conf) return fail(s, "GSS record lacks required confidentiality");
        if (s->plain.length > RECV_PLAIN_LIMIT) return fail(s, "unwrapped GSS record exceeds plaintext limit");
        s->last_confidential = !!conf;
        if (!s->plain.length) {
            release_token(&s->plain);
        } else if (s->plain.value == NULL) {
            return fail(s, "GSS provider returned an empty buffer for nonempty plaintext");
        }
    }
    available = gss_stream_pending(s);
    *received = capacity < available ? capacity : available;
    memcpy(buf, (char *)s->plain.value + s->plain_used, *received);
    s->plain_used += *received;
    if (s->plain_used == s->plain.length) {
        release_token(&s->plain);
        s->plain_used = 0;
    }
    return GSS_STREAM_OK;
}
