/* SPDX-License-Identifier: Apache-2.0 */
/* Private transport operations shared with the deterministic driver unit test.
 * Copyright 2026 Rainer Gerhards and Adiscon GmbH.
 */
#ifndef INCLUDED_NSD_MBEDTLS_IO_H
#define INCLUDED_NSD_MBEDTLS_IO_H

/* Disable all BIO I/O before the transport can release or reuse its fd. */
static void disconnectTls(nsd_mbedtls_t *stream) {
    stream->state = MBED_STREAM_CLOSED;
    stream->sock = -1;
    mbedtls_ssl_set_bio(&stream->ssl, NULL, NULL, NULL, NULL);
}

static int socketFlags(const nsd_mbedtls_t *stream) {
#ifdef MSG_DONTWAIT
    return stream->nonblockingIo ? MSG_DONTWAIT : 0;
#else
    return stream->nonblockingIo ? MSG_NONBLOCK : 0;
#endif
}

static int bioResult(ssize_t count, int writing) {
    if (count >= 0) return (int)count;
#if EAGAIN != EWOULDBLOCK
    if (errno == EWOULDBLOCK) return writing ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_SSL_WANT_READ;
#endif
    if (errno == EAGAIN || errno == EINTR) return writing ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_SSL_WANT_READ;
    if (errno == ECONNRESET || errno == EPIPE) return MBEDTLS_ERR_NET_CONN_RESET;
    return writing ? MBEDTLS_ERR_NET_SEND_FAILED : MBEDTLS_ERR_NET_RECV_FAILED;
}

static int writeTransport(void *context, const unsigned char *data, size_t size) {
    nsd_mbedtls_t *stream = context;
    int flags = socketFlags(stream);
#ifdef MSG_NOSIGNAL
    flags |= MSG_NOSIGNAL;
#endif
    return bioResult(send(stream->sock, data, size > INT_MAX ? INT_MAX : size, flags), 1);
}

static int readTransport(void *context, unsigned char *data, size_t size) {
    nsd_mbedtls_t *stream = context;
    return bioResult(recv(stream->sock, data, size > INT_MAX ? INT_MAX : size, socketFlags(stream)), 0);
}

static rsRetVal tlsStatus(nsd_mbedtls_t *stream, int code, unsigned *direction, rsRetVal failure) {
    if (code == MBEDTLS_ERR_SSL_WANT_READ || code == MBEDTLS_ERR_SSL_WANT_WRITE) {
        *direction = code == MBEDTLS_ERR_SSL_WANT_READ ? NSDSEL_RD : NSDSEL_WR;
        return RS_RET_RETRY;
    }
    if (code == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) {
        stream->state = MBED_STREAM_PEER_CLOSED;
        return RS_RET_CLOSED;
    }
    disconnectTls(stream);
    if (code == 0) return RS_RET_CLOSED;
    return tlsError(failure, code);
}

/* The single transition that permits application data applies to both roles,
 * including a handshake resumed on a later readiness notification. */
static rsRetVal authorizeStream(nsd_mbedtls_t *stream, unsigned *direction) {
    if (stream->state == MBED_STREAM_AUTHORIZED) return RS_RET_OK;
    if (stream->state == MBED_STREAM_PENDING_SERVER) {
        rsRetVal status = setupTls(stream, MBEDTLS_SSL_IS_SERVER);
        if (status != RS_RET_OK) {
            disconnectTls(stream);
            return status;
        }
    }
    if (stream->state != MBED_STREAM_HANDSHAKE) return RS_RET_CONNECTION_ABORTREQ;
    int code = mbedtls_ssl_handshake(&stream->ssl);
    if (code != 0) return tlsStatus(stream, code, direction, RS_RET_TLS_HANDSHAKE_ERR);
    rsRetVal status = mbed_policy_check_authorized(stream);
    if (status == RS_RET_OK)
        stream->state = MBED_STREAM_AUTHORIZED;
    else
        disconnectTls(stream);
    return status;
}

static rsRetVal receiveTls(nsd_mbedtls_t *stream, uchar *buffer, ssize_t *size, int *oserr, unsigned *direction) {
    const ssize_t capacity = *size;
    *size = 0;
    *oserr = 0;
    *direction = NSDSEL_RD;
    if (capacity <= 0) return RS_RET_INVALID_PARAMS;
    stream->nonblockingIo = 1;
    rsRetVal status = authorizeStream(stream, direction);
    if (status == RS_RET_OK) {
        int received = mbedtls_ssl_read(&stream->ssl, buffer, (size_t)capacity);
        if (received > 0) {
            *size = received;
        } else {
            status = tlsStatus(stream, received, direction, RS_RET_RCV_ERR);
        }
    }
    stream->nonblockingIo = 0;
    return status;
}

/* NSD Send has no readiness output. It preserves the transport's blocking
 * mode for outbound streams, as omfwd normally uses socket backpressure.
 * A WANT in either direction leaves the write pending. Its caller must
 * retry with the same arguments before starting another TLS write. */
static rsRetVal sendTls(nsd_mbedtls_t *stream, uchar *buffer, ssize_t *size) {
    const ssize_t requested = *size;
    *size = 0;
    if (requested < 0) return RS_RET_INVALID_PARAMS;
    unsigned direction;
    rsRetVal status = authorizeStream(stream, &direction);
    if (status != RS_RET_OK || requested == 0) return status;
    int sent = mbedtls_ssl_write(&stream->ssl, buffer, (size_t)requested);
    if (sent <= 0) return tlsStatus(stream, sent, &direction, RS_RET_IO_ERROR);
    *size = sent;
    return RS_RET_OK;
}

#endif
