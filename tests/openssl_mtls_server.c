/* SPDX-FileCopyrightText: 2026 Adiscon GmbH
 * SPDX-License-Identifier: Apache-2.0
 */

/* Accept one mutually authenticated TLS stream and capture its application bytes
 * for the forwarding tests. Publish readiness only after loading credentials
 * and applying the optional OPENSSL_MTLS_CFG commands.
 */
#include "config.h"

#include "minitcp_listener.h"

#include <ctype.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include <openssl/err.h>
#include <openssl/ssl.h>

static void tls_error(const char *message) {
    fprintf(stderr, "OPENSSL-MTLS: %s\n", message);
    ERR_print_errors_fp(stderr);
}

#if OPENSSL_VERSION_NUMBER >= 0x10002000L
static char *trim(char *value) {
    while (isspace((unsigned char)*value)) {
        ++value;
    }
    char *end = value + strlen(value);
    while (end > value && isspace((unsigned char)end[-1])) {
        *--end = '\0';
    }
    return value;
}

static int configure_tls(SSL_CTX *ctx, const char *settings) {
    if (settings == NULL || *settings == '\0') {
        return 1;
    }
    SSL_CONF_CTX *conf = SSL_CONF_CTX_new();
    if (conf == NULL) {
        tls_error("SSL_CONF_CTX_new failed");
        return 0;
    }
    char *commands = strdup(settings);
    if (commands == NULL) {
        perror("OPENSSL-MTLS: strdup");
        SSL_CONF_CTX_free(conf);
        return 0;
    }
    SSL_CONF_CTX_set_ssl_ctx(conf, ctx);
    SSL_CONF_CTX_set_flags(
        conf, SSL_CONF_FLAG_FILE | SSL_CONF_FLAG_SERVER | SSL_CONF_FLAG_SHOW_ERRORS | SSL_CONF_FLAG_CERTIFICATE);
    int ok = 0;
    for (char *line = commands; line != NULL;) {
        char *next = strpbrk(line, "\n;");
        if (next != NULL) {
            *next++ = '\0';
        }
        char *command = trim(line);
        line = next;
        if (*command == '\0') {
            continue;
        }
        char *value = strchr(command, '=');
        if (value == NULL) {
            fprintf(stderr, "OPENSSL-MTLS: expected name=value in OPENSSL_MTLS_CFG: %s\n", command);
            goto done;
        }
        *value++ = '\0';
        if (SSL_CONF_cmd(conf, trim(command), trim(value)) <= 0) {
            fprintf(stderr, "OPENSSL-MTLS: invalid SSL_CONF command: %s\n", command);
            ERR_print_errors_fp(stderr);
            goto done;
        }
    }
    ok = SSL_CONF_CTX_finish(conf) == 1;
    if (!ok) {
        tls_error("SSL_CONF_CTX_finish failed");
    }

done:
    free(commands);
    SSL_CONF_CTX_free(conf);
    return ok;
}
#else
static int configure_tls(SSL_CTX *ctx, const char *settings) {
    (void)ctx;
    if (settings == NULL || *settings == '\0') {
        return 1;
    }
    fprintf(stderr, "OPENSSL-MTLS: OPENSSL_MTLS_CFG requires OpenSSL 1.0.2 or later\n");
    return 0;
}
#endif

static SSL_CTX *make_context(const char *cert_file, const char *key_file, const char *ca_file) {
#if OPENSSL_VERSION_NUMBER < 0x10100000L
    SSL_library_init();
    SSL_load_error_strings();
    SSL_CTX *ctx = SSL_CTX_new(SSLv23_server_method());
#else
    SSL_CTX *ctx = SSL_CTX_new(TLS_server_method());
#endif
    if (ctx == NULL) {
        tls_error("SSL_CTX_new failed");
        return NULL;
    }
    if (SSL_CTX_use_certificate_chain_file(ctx, cert_file) != 1 ||
        SSL_CTX_use_PrivateKey_file(ctx, key_file, SSL_FILETYPE_PEM) != 1) {
        tls_error("could not load server certificate and key");
        goto failed;
    }
    if (SSL_CTX_load_verify_locations(ctx, ca_file, NULL) != 1) {
        tls_error("could not load trusted client CA");
        goto failed;
    }
    STACK_OF(X509_NAME) *ca_names = SSL_load_client_CA_file(ca_file);
    if (ca_names == NULL) {
        tls_error("could not load client CA names");
        goto failed;
    }
    SSL_CTX_set_client_CA_list(ctx, ca_names);
    if (!configure_tls(ctx, getenv("OPENSSL_MTLS_CFG"))) {
        goto failed;
    }
    if (SSL_CTX_check_private_key(ctx) != 1) {
        tls_error("server certificate and key do not match");
        goto failed;
    }
#if OPENSSL_VERSION_NUMBER >= 0x10101000L
    const int minimum = SSL_CTX_get_min_proto_version(ctx);
    const int maximum = SSL_CTX_get_max_proto_version(ctx);
    if (minimum != 0 && maximum != 0 && minimum > maximum) {
        tls_error("minimum TLS version exceeds maximum");
        goto failed;
    }
#endif
    SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER | SSL_VERIFY_FAIL_IF_NO_PEER_CERT, NULL);
#ifdef SSL_OP_IGNORE_UNEXPECTED_EOF
    /* Some forwarding clients close TCP without sending a TLS close_notify. */
    SSL_CTX_set_options(ctx, SSL_OP_IGNORE_UNEXPECTED_EOF);
#endif
    return ctx;

failed:
    SSL_CTX_free(ctx);
    return NULL;
}

static int capture_stream(SSL *session, FILE *output) {
    unsigned char buffer[8192];
    for (;;) {
        ERR_clear_error();
        errno = 0;
        const int received = SSL_read(session, buffer, sizeof(buffer));
        if (received <= 0) {
            const int error = SSL_get_error(session, received);
            if (error == SSL_ERROR_ZERO_RETURN ||
                (error == SSL_ERROR_SYSCALL && received == 0 && errno == 0 && ERR_peek_error() == 0)) {
                return 1;
            }
            if (error == SSL_ERROR_SYSCALL && errno == EINTR) {
                continue;
            }
            if (error == SSL_ERROR_SYSCALL && errno != 0) {
                perror("OPENSSL-MTLS: SSL_read");
            }
            tls_error("SSL_read failed");
            return 0;
        }
        if (fwrite(buffer, 1, (size_t)received, output) != (size_t)received || fflush(output) != 0) {
            perror("OPENSSL-MTLS: capture write");
            return 0;
        }
    }
}

int main(int argc, char **argv) {
    if (argc != 7) {
        fprintf(stderr, "Usage: %s PORT CERT_FILE KEY_FILE CA_FILE PORT_FILE OUTPUT_FILE\n", argv[0]);
        return EXIT_FAILURE;
    }
    char *end;
    errno = 0;
    const long requested_port = strtol(argv[1], &end, 10);
    if (end == argv[1] || *end != '\0' || errno == ERANGE || requested_port < 0 || requested_port > 65535) {
        fprintf(stderr, "OPENSSL-MTLS: invalid port: %s\n", argv[1]);
        return EXIT_FAILURE;
    }
    if (signal(SIGPIPE, SIG_IGN) == SIG_ERR) {
        perror("OPENSSL-MTLS: signal");
        return EXIT_FAILURE;
    }
    SSL_CTX *ctx = make_context(argv[2], argv[3], argv[4]);
    if (ctx == NULL) {
        return EXIT_FAILURE;
    }

    int status = EXIT_FAILURE;
    int port = (int)requested_port;
    int listener = -1;
    int client = -1;
    FILE *output = NULL;
    SSL *session = NULL;

    listener = minitcp_listener_open(NULL, &port, 0, 0, 0, 0);
    if (listener < 0 || listen(listener, 1) < 0) {
        perror("OPENSSL-MTLS: listen");
        goto done;
    }
    output = fopen(argv[6], "wb");
    if (output == NULL) {
        perror("OPENSSL-MTLS: capture file");
        goto done;
    }
    if (minitcp_listener_publish(argv[5], port) < 0) {
        perror("OPENSSL-MTLS: port file");
        goto done;
    }
    do {
        client = accept(listener, NULL, NULL);
    } while (client == -1 && errno == EINTR);
    if (client < 0) {
        perror("OPENSSL-MTLS: accept");
        goto done;
    }
    close(listener);
    listener = -1;

    session = SSL_new(ctx);
    if (session == NULL || SSL_set_fd(session, client) != 1) {
        tls_error("could not set up TLS session");
        goto done;
    }
    ERR_clear_error();
    if (SSL_accept(session) != 1) {
        tls_error("SSL_accept failed");
        goto done;
    }
    if (capture_stream(session, output)) {
        status = EXIT_SUCCESS;
        SSL_shutdown(session);
    }

done:
    SSL_free(session);
    if (client >= 0) {
        close(client);
    }
    if (listener >= 0) {
        close(listener);
    }
    if (output != NULL && fclose(output) != 0) {
        perror("OPENSSL-MTLS: closing capture file");
        status = EXIT_FAILURE;
    }
    SSL_CTX_free(ctx);
    return status;
}
