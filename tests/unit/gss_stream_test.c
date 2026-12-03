/* SPDX-License-Identifier: Apache-2.0 */
/* Check the stream's poll contract with connected nonblocking socketpairs.
 * With --realm, credentials for host/localhost enable both protection profiles.
 * Fill the acceptor's socket to force a writable retry for its final handshake
 * token. A small send buffer forces partial application writes; small reads
 * force delivery of cached plaintext. Counts, protection and byte identity
 * prove that retrying never duplicates or loses a plaintext prefix. Each
 * loop bound is a watchdog. Deadline tests wait for the advertised monotonic
 * timeout and require expiry without a new socket event. A long deadline must
 * remain positive and saturate the poll interval rather than wrap. */
#ifdef HAVE_CONFIG_H
    #include "config.h"
#endif
#include "gss_stream.h"

#include <arpa/inet.h>
#include <errno.h>
#include <stdint.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            exit(1);                                                        \
        }                                                                   \
    } while (0)

struct peers {
    int fd[2];
    gss_stream_t *sender;
    gss_stream_t *receiver;
};

static void open_peers(struct peers *p, int encrypt, int require_encryption, uint64_t timeout) {
    const int size = 1024;
    int i;
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, p->fd) == 0);
    for (i = 0; i < 2; i++) {
        const int flags = fcntl(p->fd[i], F_GETFL);
        CHECK(flags >= 0);
        CHECK(fcntl(p->fd[i], F_SETFL, flags | O_NONBLOCK) == 0);
        CHECK(setsockopt(p->fd[i], SOL_SOCKET, SO_SNDBUF, &size, sizeof(size)) == 0);
    }
    p->sender = gss_stream_new(p->fd[0], GSS_STREAM_INITIATOR, NULL, "localhost", encrypt, timeout);
    p->receiver = gss_stream_new(p->fd[1], GSS_STREAM_ACCEPTOR, NULL, NULL, require_encryption, timeout);
    CHECK(p->sender && p->receiver);
}

static void close_peers(struct peers *p) {
    gss_stream_free(p->sender);
    gss_stream_free(p->receiver);
    CHECK(close(p->fd[0]) == 0);
    CHECK(close(p->fd[1]) == 0);
}

static void wait_for_deadline(gss_stream_t *s) {
    int remaining;
    while ((remaining = gss_stream_timeout_ms(s)) > 0) CHECK(poll(NULL, 0, remaining) == 0 || errno == EINTR);
    CHECK(remaining == 0);
}

static void test_lifecycle(void) {
    struct peers p;
    const unsigned char header[4] = {0, 0, 0, 1};
    open_peers(&p, 1, 0, 100);
    CHECK(gss_stream_initial_header(NULL, header) == -1);
    CHECK(gss_stream_initial_header(p.sender, header) == -1);
    CHECK(gss_stream_initial_header(p.receiver, NULL) == -1);
    CHECK(gss_stream_initial_header(p.receiver, header) == 0);
    CHECK(gss_stream_initial_header(p.receiver, header) == -1);
    close_peers(&p);
    open_peers(&p, 1, 0, 100);
    CHECK(gss_stream_events(p.receiver) == POLLIN);
    wait_for_deadline(p.receiver);
    CHECK(gss_stream_handshake(p.receiver) == GSS_STREAM_ERROR);
    CHECK(strstr(gss_stream_error(p.receiver), "deadline"));
    close_peers(&p);

    open_peers(&p, 1, 0, UINT64_C(5000000000));
    CHECK(gss_stream_timeout_ms(p.receiver) == INT_MAX);
    close_peers(&p);
    open_peers(&p, 1, 0, UINT64_MAX);
    CHECK(gss_stream_timeout_ms(p.receiver) == INT_MAX);
    close_peers(&p);

    open_peers(&p, 1, 0, 0);
    CHECK(gss_stream_timeout_ms(p.receiver) == -1);
    CHECK(gss_stream_handshake(p.receiver) == GSS_STREAM_AGAIN);
    CHECK(shutdown(p.fd[0], SHUT_WR) == 0);
    CHECK(gss_stream_handshake(p.receiver) == GSS_STREAM_ERROR);
    CHECK(strstr(gss_stream_error(p.receiver), "closed"));
    close_peers(&p);
}

static size_t fill_socket(int fd) {
    unsigned char filler[1024] = {0};
    size_t filled = 0, chunk = sizeof(filler);
    for (;;) {
        ssize_t n = send(fd, filler, chunk, 0);
        if (n > 0) {
            filled += (size_t)n;
        } else {
            CHECK(n < 0);
            if (errno == EINTR) continue;
#if EAGAIN != EWOULDBLOCK
            CHECK(errno == EAGAIN || errno == EWOULDBLOCK);
#else
            CHECK(errno == EAGAIN);
#endif
            if (chunk == 1) break;
            chunk = 1;
        }
    }
    return filled;
}

static void drain_filler(int fd, size_t remaining) {
    unsigned char buf[1024];
    while (remaining) {
        size_t i;
        ssize_t n = recv(fd, buf, remaining < sizeof(buf) ? remaining : sizeof(buf), 0);
        if (n < 0 && errno == EINTR) continue;
        CHECK(n > 0);
        for (i = 0; i < (size_t)n; i++) CHECK(buf[i] == 0);
        remaining -= (size_t)n;
    }
}

static size_t stall_final_handshake(struct peers *p) {
    size_t filled;
    enum gss_stream_result rc = gss_stream_handshake(p->sender);
    if (rc == GSS_STREAM_ERROR) fprintf(stderr, "%s\n", gss_stream_error(p->sender));
    CHECK(rc == GSS_STREAM_AGAIN && gss_stream_events(p->sender) == POLLIN);
    filled = fill_socket(p->fd[1]);
    CHECK(filled);
    rc = gss_stream_handshake(p->receiver);
    if (rc == GSS_STREAM_ERROR) fprintf(stderr, "%s\n", gss_stream_error(p->receiver));
    CHECK(rc == GSS_STREAM_AGAIN && gss_stream_events(p->receiver) == POLLOUT);
    return filled;
}

static void establish(struct peers *p) {
    size_t filled = stall_final_handshake(p);
    drain_filler(p->fd[0], filled);
    CHECK(gss_stream_handshake(p->receiver) == GSS_STREAM_OK);
    CHECK(gss_stream_handshake(p->sender) == GSS_STREAM_OK);
    CHECK(gss_stream_timeout_ms(p->receiver) == -1);
    CHECK(gss_stream_timeout_ms(p->sender) == -1);
}

/* A protocol detector may consume the real initial header before handing
 * the connection to the acceptor. The remaining bytes must still complete
 * mutual authentication, and a second header must be rejected. */
static void test_initial_header_handshake(void) {
    struct peers p;
    unsigned char header[4];
    size_t got = 0;
    open_peers(&p, 1, 0, 5000);
    CHECK(gss_stream_handshake(p.sender) == GSS_STREAM_AGAIN);
    while (got < sizeof(header)) {
        ssize_t n = recv(p.fd[1], header + got, sizeof(header) - got, 0);
        if (n < 0 && errno == EINTR) continue;
        CHECK(n > 0);
        got += (size_t)n;
    }
    CHECK(gss_stream_initial_header(p.receiver, header) == 0);
    CHECK(gss_stream_initial_header(p.receiver, header) == -1);
    establish(&p);
    close_peers(&p);
}

/* Reinsert one real protected record in pieces on the same connection. No
 * plaintext may escape until the final byte is available and authenticated.
 * Then queue two whole records and consume both without a readiness wait. */
static void test_record_framing(struct peers *p) {
    const char message[] = "fragment";
    unsigned char wire[2048], output[sizeof(message)];
    uint32_t header;
    size_t i, n, expected, got = 0;
    CHECK(gss_stream_send(p->sender, message, sizeof(message), &n) == GSS_STREAM_OK && n == sizeof(message));
    for (expected = sizeof(header); got < expected;) {
        ssize_t bytes = recv(p->fd[1], wire + got, expected - got, 0);
        if (bytes < 0 && errno == EINTR) continue;
        CHECK(bytes > 0);
        got += (size_t)bytes;
        if (got == sizeof(header)) {
            memcpy(&header, wire, sizeof(header));
            CHECK(ntohl(header) > 1 && ntohl(header) <= sizeof(wire) - sizeof(header));
            expected = sizeof(header) + ntohl(header);
        }
    }
    for (i = 0; i < sizeof(header); i++) {
        CHECK(send(p->fd[0], wire + i, 1, 0) == 1);
        CHECK(gss_stream_recv(p->receiver, output, sizeof(output), &n) == GSS_STREAM_AGAIN && !n);
        CHECK(gss_stream_timeout_ms(p->receiver) >= 0);
    }
    n = got - sizeof(header) - 1;
    CHECK(send(p->fd[0], wire + sizeof(header), n, 0) == (ssize_t)n);
    CHECK(gss_stream_recv(p->receiver, output, sizeof(output), &n) == GSS_STREAM_AGAIN && !n);
    CHECK(send(p->fd[0], wire + got - 1, 1, 0) == 1);
    CHECK(gss_stream_recv(p->receiver, output, sizeof(output), &n) == GSS_STREAM_OK && n == sizeof(message));
    CHECK(!memcmp(output, message, sizeof(message)) && gss_stream_timeout_ms(p->receiver) == -1);

    CHECK(gss_stream_send(p->sender, "1", 1, &n) == GSS_STREAM_OK && n == 1);
    CHECK(gss_stream_send(p->sender, "2", 1, &n) == GSS_STREAM_OK && n == 1);
    CHECK(gss_stream_recv(p->receiver, output, sizeof(output), &n) == GSS_STREAM_OK && n == 1 && output[0] == '1');
    CHECK(gss_stream_recv(p->receiver, output, sizeof(output), &n) == GSS_STREAM_OK && n == 1 && output[0] == '2');
}

static void test_transfer(int encrypt) {
    static unsigned char payload[150135], output[sizeof(payload)];
    struct peers p;
    size_t sent = 0, got = 0, retries = 0, remainders = 0, i, n;
    enum gss_stream_result rc;

    open_peers(&p, encrypt, 0, 5000);
    establish(&p);
    for (i = 0; i < sizeof(payload); i++) payload[i] = (unsigned char)(i * 13);
    for (i = 0; i < 10000 && (sent < sizeof(payload) || got < sizeof(output)); i++) {
        if (sent < sizeof(payload)) {
            rc = gss_stream_send(p.sender, payload + sent, sizeof(payload) - sent, &n);
            if (rc == GSS_STREAM_AGAIN) {
                CHECK(!n && gss_stream_events(p.sender) == POLLOUT);
                retries++;
            } else {
                CHECK(rc == GSS_STREAM_OK && n && n <= 65536);
            }
            sent += n;
        }
        if (got < sizeof(output)) {
            size_t cap = sizeof(output) - got;
            rc = gss_stream_recv(p.receiver, output + got, cap > 1023 ? 1023 : cap, &n);
            if (rc == GSS_STREAM_AGAIN) {
                CHECK(!n && gss_stream_events(p.receiver) == POLLIN);
            } else {
                CHECK(rc == GSS_STREAM_OK && n && gss_stream_last_confidential(p.receiver) == encrypt);
            }
            if (gss_stream_pending(p.receiver)) remainders++;
            got += n;
        }
    }
    CHECK(sent == sizeof(payload) && got == sizeof(output) && !memcmp(payload, output, got));
    CHECK(retries && remainders && gss_stream_last_confidential(p.sender) == encrypt);
    CHECK(gss_stream_recv(p.receiver, output, 1, &n) == GSS_STREAM_AGAIN && !n);
    CHECK(gss_stream_timeout_ms(p.receiver) == -1);
    test_record_framing(&p);
    CHECK(shutdown(p.fd[0], SHUT_WR) == 0);
    CHECK(gss_stream_recv(p.receiver, output, 1, &n) == GSS_STREAM_EOF && !n);
    printf("confidential=%d, %zu bytes, %zu write retries, %zu reads with pending plaintext\n", encrypt, got, retries,
           remainders);
    close_peers(&p);
}

static void test_partial_record_deadlines(void) {
    static unsigned char payload[65536];
    struct peers p;
    size_t n;
    open_peers(&p, 1, 1, 1500);
    establish(&p);
    CHECK(gss_stream_send(p.sender, payload, sizeof(payload), &n) == GSS_STREAM_AGAIN && !n);
    CHECK(gss_stream_recv(p.receiver, payload, sizeof(payload), &n) == GSS_STREAM_AGAIN && !n);
    CHECK(gss_stream_events(p.sender) == POLLOUT && gss_stream_events(p.receiver) == POLLIN);
    wait_for_deadline(p.receiver);
    CHECK(gss_stream_recv(p.receiver, payload, sizeof(payload), &n) == GSS_STREAM_ERROR && !n);
    CHECK(strstr(gss_stream_error(p.receiver), "deadline"));
    wait_for_deadline(p.sender);
    CHECK(gss_stream_send(p.sender, payload, sizeof(payload), &n) == GSS_STREAM_ERROR && !n);
    CHECK(strstr(gss_stream_error(p.sender), "deadline"));
    close_peers(&p);
}

static void test_protection_policy(void) {
    struct peers p;
    size_t n;
    char byte = 'a';
    enum gss_stream_result rc;
    open_peers(&p, 0, 1, 5000);
    CHECK(gss_stream_handshake(p.sender) == GSS_STREAM_AGAIN);
    rc = gss_stream_handshake(p.receiver);
    /* Providers may reject at negotiation or expose confidentiality capability
     * independently of the sender's per-record preference. In either case,
     * the receiver must never deliver the integrity-only byte. */
    if (rc == GSS_STREAM_ERROR) {
        CHECK(strstr(gss_stream_error(p.receiver), "required protection"));
    } else {
        CHECK(rc == GSS_STREAM_OK && gss_stream_handshake(p.sender) == GSS_STREAM_OK);
        CHECK(gss_stream_send(p.sender, &byte, 1, &n) == GSS_STREAM_OK && n == 1);
        CHECK(gss_stream_recv(p.receiver, &byte, 1, &n) == GSS_STREAM_ERROR && !n);
        CHECK(strstr(gss_stream_error(p.receiver), "required confidentiality"));
    }
    close_peers(&p);
}

int main(int argc, char **argv) {
    struct peers p;
    test_lifecycle();
    if (argc == 1) return 0;
    CHECK(argc == 2 && !strcmp(argv[1], "--realm"));
    test_initial_header_handshake();
    test_transfer(0);
    test_transfer(1);
    test_partial_record_deadlines();
    test_protection_policy();
    /* Stop with both sides of a mutual authentication still pending, all
     * timers disabled and the acceptor's final output socket full. */
    open_peers(&p, 1, 0, 0);
    stall_final_handshake(&p);
    CHECK(gss_stream_timeout_ms(p.sender) == -1 && gss_stream_timeout_ms(p.receiver) == -1);
    close_peers(&p);
    return 0;
}
