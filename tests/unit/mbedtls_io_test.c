/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Rainer Gerhards and Adiscon GmbH. */
/* Exercise the driver's actual I/O transitions with scripted library results.
 * Call counts show whether any application I/O occurred before authorization.
 * A local socketpair tests the real transport callbacks without a network or timer.
 */
#include "config.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include "rsyslog.h"
#include "syslogd-types.h"
#include "nsd_mbedtls.h"

#define CHECK(expr)                                                    \
    do {                                                               \
        if (!(expr)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); \
            return 1;                                                  \
        }                                                              \
    } while (0)

static struct {
    rsRetVal setup_result;
    int setups;
    int handshake_result;
    int handshakes;
    rsRetVal verification_result;
    int verifications;
    int record_result;
    int reads;
    int writes;
} script;

static rsRetVal setupTls(nsd_mbedtls_t *stream, int role) {
    ++script.setups;
    if (role != MBEDTLS_SSL_IS_SERVER) return RS_RET_INVALID_PARAMS;
    if (script.setup_result == RS_RET_OK) stream->state = MBED_STREAM_HANDSHAKE;
    return script.setup_result;
}

static int handshake_result(mbedtls_ssl_context *ssl) {
    (void)ssl;
    ++script.handshakes;
    return script.handshake_result;
}

static rsRetVal authorization_result(nsd_mbedtls_t *stream) {
    (void)stream;
    ++script.verifications;
    return script.verification_result;
}

static int read_result(mbedtls_ssl_context *ssl, unsigned char *data, size_t size) {
    (void)ssl;
    (void)data;
    (void)size;
    ++script.reads;
    return script.record_result;
}

static int write_result(mbedtls_ssl_context *ssl, const unsigned char *data, size_t size) {
    (void)ssl;
    (void)data;
    (void)size;
    ++script.writes;
    return script.record_result;
}

static rsRetVal tlsError(rsRetVal status, int code) {
    (void)code;
    return status;
}

#define mbedtls_ssl_handshake handshake_result
#define mbed_policy_check_authorized authorization_result
#define mbedtls_ssl_read read_result
#define mbedtls_ssl_write write_result
#include "nsd_mbedtls_io.h"

static int check_authorization(nsd_mbedtls_t *stream) {
    unsigned char data[8] = {0};
    unsigned direction = 0;
    int oserr = -1;
    ssize_t size = sizeof(data);
    stream->state = MBED_STREAM_PENDING_SERVER;
    script.setup_result = RS_RET_CONFIG_ERROR;
    CHECK(receiveTls(stream, data, &size, &oserr, &direction) == RS_RET_CONFIG_ERROR);
    CHECK(size == 0 && script.setups == 1 && script.handshakes == 0 && script.reads == 0);
    stream->state = MBED_STREAM_PENDING_SERVER;
    script.setup_result = RS_RET_OK;
    size = sizeof(data);
    script.handshake_result = MBEDTLS_ERR_SSL_WANT_WRITE;
    CHECK(receiveTls(stream, data, &size, &oserr, &direction) == RS_RET_RETRY);
    CHECK(direction == NSDSEL_WR && size == 0 && oserr == 0);
    CHECK(stream->state == MBED_STREAM_HANDSHAKE && stream->nonblockingIo == 0);
    CHECK(script.setups == 2 && script.handshakes == 1 && script.verifications == 0 && script.reads == 0);

    script.handshake_result = 0;
    script.verification_result = RS_RET_CERT_INVALID;
    size = sizeof(data);
    CHECK(sendTls(stream, data, &size) == RS_RET_CERT_INVALID);
    CHECK(size == 0 && stream->state == MBED_STREAM_CLOSED && stream->sock == -1);
    CHECK(script.verifications == 1 && script.writes == 0);
    size = sizeof(data);
    CHECK(sendTls(stream, data, &size) == RS_RET_CONNECTION_ABORTREQ);
    CHECK(script.handshakes == 2 && script.verifications == 1 && script.writes == 0);

    stream->state = MBED_STREAM_HANDSHAKE;
    script.handshake_result = MBEDTLS_ERR_SSL_WANT_READ;
    size = sizeof(data);
    CHECK(sendTls(stream, data, &size) == RS_RET_RETRY && size == 0);
    CHECK(script.writes == 0 && script.verifications == 1);
    script.handshake_result = 0;
    script.verification_result = RS_RET_OK;
    script.record_result = 3;
    /* tcpclt retries the original buffer and restores the requested length. */
    size = sizeof(data);
    CHECK(sendTls(stream, data, &size) == RS_RET_OK && size == 3);
    CHECK(stream->state == MBED_STREAM_AUTHORIZED && script.writes == 1);
    CHECK(script.handshakes == 4 && script.verifications == 2);
    stream->state = MBED_STREAM_HANDSHAKE;
    script.verification_result = RS_RET_CERT_INVALID;
    size = sizeof(data);
    CHECK(receiveTls(stream, data, &size, &oserr, &direction) == RS_RET_CERT_INVALID);
    CHECK(size == 0 && script.reads == 0 && stream->state == MBED_STREAM_CLOSED);
    return 0;
}

static int check_record_outcomes(nsd_mbedtls_t *stream) {
    unsigned char data[4] = {0};
    unsigned direction = NSDSEL_WR;
    int oserr = -1;
    ssize_t size = 0;
    memset(&script, 0, sizeof(script));
    stream->state = MBED_STREAM_AUTHORIZED;
    CHECK(receiveTls(stream, data, &size, &oserr, &direction) == RS_RET_INVALID_PARAMS);
    CHECK(size == 0 && script.reads == 0);
    script.record_result = MBEDTLS_ERR_SSL_WANT_READ;
    size = sizeof(data);
    CHECK(receiveTls(stream, data, &size, &oserr, &direction) == RS_RET_RETRY);
    CHECK(size == 0 && direction == NSDSEL_RD);
    script.record_result = MBEDTLS_ERR_SSL_WANT_WRITE;
    size = sizeof(data);
    CHECK(receiveTls(stream, data, &size, &oserr, &direction) == RS_RET_RETRY);
    CHECK(size == 0 && direction == NSDSEL_WR);
    script.record_result = 2;
    size = sizeof(data);
    CHECK(receiveTls(stream, data, &size, &oserr, &direction) == RS_RET_OK && size == 2);
    script.record_result = MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY;
    size = sizeof(data);
    CHECK(receiveTls(stream, data, &size, &oserr, &direction) == RS_RET_CLOSED);
    CHECK(size == 0 && stream->state == MBED_STREAM_PEER_CLOSED);
    stream->state = MBED_STREAM_AUTHORIZED;
    script.record_result = 0;
    size = sizeof(data);
    CHECK(receiveTls(stream, data, &size, &oserr, &direction) == RS_RET_CLOSED);
    CHECK(size == 0 && stream->state == MBED_STREAM_CLOSED && stream->sock == -1);
    stream->state = MBED_STREAM_AUTHORIZED;
    script.record_result = MBEDTLS_ERR_SSL_INTERNAL_ERROR;
    size = sizeof(data);
    CHECK(receiveTls(stream, data, &size, &oserr, &direction) == RS_RET_RCV_ERR);
    CHECK(size == 0 && stream->state == MBED_STREAM_CLOSED);
    CHECK(script.reads == 6 && script.handshakes == 0 && script.verifications == 0);
    return 0;
}

static int check_transport(nsd_mbedtls_t *stream) {
    int pair[2];
    unsigned char byte = 0;
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
    CHECK(fcntl(pair[1], F_SETFL, O_NONBLOCK) == 0);
    stream->sock = pair[0];
    stream->nonblockingIo = 1;
    CHECK(readTransport(stream, &byte, 1) == MBEDTLS_ERR_SSL_WANT_READ);
    CHECK(writeTransport(stream, (const unsigned char *)"a", 1) == 1);
    CHECK(recv(pair[1], &byte, 1, 0) == 1 && byte == 'a');
    CHECK(send(pair[1], "b", 1, 0) == 1);
    CHECK(readTransport(stream, &byte, 1) == 1 && byte == 'b');
    CHECK(shutdown(pair[1], SHUT_WR) == 0);
    CHECK(readTransport(stream, &byte, 1) == 0);
    CHECK(close(pair[0]) == 0 && close(pair[1]) == 0);
    stream->sock = -1;
    errno = EAGAIN;
    CHECK(bioResult(-1, 1) == MBEDTLS_ERR_SSL_WANT_WRITE);
    errno = EINTR;
    CHECK(bioResult(-1, 0) == MBEDTLS_ERR_SSL_WANT_READ);
    errno = EPIPE;
    CHECK(bioResult(-1, 1) == MBEDTLS_ERR_NET_CONN_RESET);
    return 0;
}

int main(void) {
    nsd_mbedtls_t stream = {0};
    int result;
    mbedtls_ssl_init(&stream.ssl);
    result = check_authorization(&stream) || check_record_outcomes(&stream) || check_transport(&stream);
    mbedtls_ssl_free(&stream.ssl);
    return result;
}
