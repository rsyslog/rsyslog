/* SPDX-License-Identifier: Apache-2.0 */
#ifndef INCLUDED_HIREDIS_TLS_H
#define INCLUDED_HIREDIS_TLS_H

#include <arpa/inet.h>
#include <stdio.h>
#include <openssl/ssl.h>
#include <hiredis/hiredis.h>
#include <hiredis/hiredis_ssl.h>

/* Both modules need a connection-specific identity check, even when a
 * single trust store is shared among several Redis nodes. */
static inline SSL_CTX *redis_tls_context(const char *ca, const char *dir, const char *cert, const char *key) {
    SSL_CTX *ctx = SSL_CTX_new(TLS_client_method());
    if (ctx == NULL) return NULL;
    SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, NULL);
    /* as hiredis does it: everything else is up to the OpenSSL configuration */
    SSL_CTX_set_options(ctx, SSL_OP_NO_SSLv2 | SSL_OP_NO_SSLv3);
    if (!(ca || dir ? SSL_CTX_load_verify_locations(ctx, ca, dir) : SSL_CTX_set_default_verify_paths(ctx)) ||
        ((cert || key) &&
         (!cert || !key || !SSL_CTX_use_certificate_chain_file(ctx, cert) ||
          !SSL_CTX_use_PrivateKey_file(ctx, key, SSL_FILETYPE_PEM) || !SSL_CTX_check_private_key(ctx)))) {
        SSL_CTX_free(ctx);
        return NULL;
    }
    return ctx;
}

/* verify_name = 0 (tls_verify_name="off") skips only the check of the name;
 * the certificate must still come from a trusted CA. */
static inline int redis_start_tls(redisContext *client, SSL_CTX *ctx, const char *name, int verify_name) {
    SSL *ssl;
    unsigned char addr[sizeof(struct in6_addr)];
    int is_ip, configured;
    long verify;
    if (name == NULL) name = client->tcp.host;
    if (name == NULL || !*name) {
        if (verify_name) return REDIS_ERR;
        name = NULL;
    }
    ssl = SSL_new(ctx);
    if (ssl == NULL) return REDIS_ERR;
    is_ip = name != NULL && (inet_pton(AF_INET, name, addr) == 1 || inet_pton(AF_INET6, name, addr) == 1);
    configured = 1;
    if (verify_name)
        configured = is_ip ? X509_VERIFY_PARAM_set1_ip_asc(SSL_get0_param(ssl), name) : SSL_set1_host(ssl, name);
    if (configured && name != NULL && !is_ip) configured = SSL_set_tlsext_host_name(ssl, name);
    /* On success hiredis owns the SSL object for the connection. */
    if (configured && redisInitiateSSL(client, ssl) == REDIS_OK) return REDIS_OK;
    verify = SSL_get_verify_result(ssl);
    if (verify_name && (verify == X509_V_ERR_HOSTNAME_MISMATCH || verify == X509_V_ERR_IP_ADDRESS_MISMATCH))
        snprintf(client->errstr, sizeof(client->errstr),
                 "server certificate is not for \"%.40s\", set sni to its name or tls_verify_name=\"off\"", name);
    SSL_free(ssl);
    return REDIS_ERR;
}
#endif
