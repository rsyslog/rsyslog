/* SPDX-License-Identifier: Apache-2.0 */
/* The TLS library verifies the chain. rsyslog supplies the configured peer
 * identity policy and decides whether a completed handshake can carry data.
 *
 * Concurrency & Locking: option setters run during construction. Each TLS
 * session owns its credential and option storage except for the read-only
 * peer list, supplied by the owning configuration. The library calls the
 * verification callback synchronously on that session.
 */
#include "config.h"
#include <mbedtls/error.h>
#include <mbedtls/md.h>
#include <mbedtls/oid.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "nsd_mbedtls_policy.h"
#include "nsd_tls_auth.h"
#include "errmsg.h"
#include "rsconf.h"

static nsd_mbedtls_t *stream_from_driver(nsd_t *driver) {
    return (nsd_mbedtls_t *)(void *)driver;
}

static rsRetVal unsupported(const char *setting) {
    LogError(0, RS_RET_VALUE_NOT_SUPPORTED, "%s not supported by mbedtls netstream driver", setting);
    return RS_RET_VALUE_NOT_SUPPORTED;
}

static rsRetVal mbed_policy_set_mode(nsd_t *driver, int mode) {
    nsd_mbedtls_t *s = stream_from_driver(driver);
    if (mode != 0 && mode != 1) {
        LogError(0, RS_RET_INVALID_DRVR_MODE, "mbedtls netstream driver: invalid stream mode %d", mode);
        return RS_RET_INVALID_DRVR_MODE;
    }
    if (s->state != MBED_STREAM_NEW && mode != s->iMode) {
        return unsupported("stream mode change after connection setup");
    }
    s->iMode = mode;
    return RS_RET_OK;
}

static rsRetVal mbed_policy_set_auth(nsd_t *driver, uchar *value) {
    static const int modes[] = {[NSD_TLS_AUTH_NAME] = MBEDTLS_AUTH_CERTNAME,
                                [NSD_TLS_AUTH_PIN] = MBEDTLS_AUTH_CERTFINGERPRINT,
                                [NSD_TLS_AUTH_CHAIN] = MBEDTLS_AUTH_CERTVALID,
                                [NSD_TLS_AUTH_ANON] = MBEDTLS_AUTH_CERTANON};
    const enum nsd_tls_auth selected = nsd_tls_parse_auth((const char *)value);
    if (selected == NSD_TLS_AUTH_UNKNOWN) return unsupported((const char *)value);
    stream_from_driver(driver)->authMode = modes[selected];
    return RS_RET_OK;
}

static rsRetVal mbed_policy_set_expired(nsd_t *driver, uchar *value) {
    nsd_mbedtls_t *s = stream_from_driver(driver);
    const char *policy = value == NULL ? "off" : (const char *)value;
    if (strcasecmp(policy, "off") == 0) {
        s->permitExpiredCerts = MBEDTLS_EXPIRED_DENY;
    } else if (strcasecmp(policy, "on") == 0) {
        s->permitExpiredCerts = MBEDTLS_EXPIRED_PERMIT;
    } else if (strcasecmp(policy, "warn") == 0) {
        s->permitExpiredCerts = MBEDTLS_EXPIRED_WARN;
    } else {
        return unsupported(policy);
    }
    return RS_RET_OK;
}

static rsRetVal mbed_policy_set_peers(nsd_t *driver, permittedPeers_t *peers) {
    nsd_mbedtls_t *s = stream_from_driver(driver);
    if (peers != NULL && (s->authMode == MBEDTLS_AUTH_CERTVALID || s->authMode == MBEDTLS_AUTH_CERTANON)) {
        LogError(0, RS_RET_VALUE_NOT_IN_THIS_MODE, "mbedtls: permitted peers require x509/name or x509/fingerprint");
        return RS_RET_VALUE_NOT_IN_THIS_MODE;
    }
    s->pPermPeers = peers;
    return RS_RET_OK;
}

static rsRetVal mbed_policy_set_eku(nsd_t *driver, int enabled) {
    if (enabled != 0 && enabled != 1) return unsupported("CheckExtendedKeyPurpose value");
    stream_from_driver(driver)->dataTypeCheck = enabled ? MBEDTLS_PURPOSE : MBEDTLS_NONE;
    return RS_RET_OK;
}

static rsRetVal mbed_policy_set_san(nsd_t *driver, int enabled) {
    if (enabled != 0 && enabled != 1) return unsupported("PrioritizeSAN value");
    stream_from_driver(driver)->bSANpriority = enabled;
    return RS_RET_OK;
}

static rsRetVal mbed_policy_set_depth(nsd_t *driver, int depth) {
    if (depth < 0) return unsupported("negative certificate verification depth");
    stream_from_driver(driver)->DrvrVerifyDepth = depth;
    return RS_RET_OK;
}

static rsRetVal replace_path(const uchar **slot, const uchar *path) {
    const uchar *copy = NULL;
    if (path != NULL) {
        copy = (const uchar *)strdup((const char *)path);
        if (copy == NULL) return RS_RET_OUT_OF_MEMORY;
    }
    free((void *)*slot);
    *slot = copy;
    return RS_RET_OK;
}

static rsRetVal mbed_policy_set_ca(nsd_t *driver, const uchar *path) {
    return replace_path(&stream_from_driver(driver)->pszCAFile, path);
}

static rsRetVal mbed_policy_set_crl(nsd_t *driver, const uchar *path) {
    return replace_path(&stream_from_driver(driver)->pszCRLFile, path);
}

static rsRetVal mbed_policy_set_cert(nsd_t *driver, const uchar *path) {
    return replace_path(&stream_from_driver(driver)->pszCertFile, path);
}

static rsRetVal mbed_policy_set_key(nsd_t *driver, const uchar *path) {
    return replace_path(&stream_from_driver(driver)->pszKeyFile, path);
}

static rsRetVal mbed_policy_set_extra_ca(nsd_t *driver, const uchar *path) {
    (void)driver;
    return path == NULL ? RS_RET_OK : unsupported("extra CA files setting");
}

static rsRetVal mbed_policy_set_sni(nsd_t *driver, uchar *name) {
    (void)driver;
    return name == NULL ? RS_RET_OK : unsupported("remote SNI setting");
}

static rsRetVal mbed_policy_set_ocsp(nsd_t *driver, int enabled) {
    (void)driver;
    return enabled == 0 ? RS_RET_OK : unsupported("TLS revocation checking (OCSP)");
}

/* Install a completely parsed list. On error the old configuration stays usable. */
static rsRetVal mbed_policy_set_ciphers(nsd_t *driver, uchar *value) {
    nsd_mbedtls_t *s = stream_from_driver(driver);
    int *suites = NULL;
    /* The library retains this pointer once the TLS session is configured.
     * imtcp finishes applying listener policy before the deferred server setup. */
    if (s->state != MBED_STREAM_NEW && s->state != MBED_STREAM_PENDING_SERVER) {
        return unsupported("cipher suite change on a configured session");
    }
    if (value != NULL && *value != '\0') {
        char *words = strdup((const char *)value);
        if (words == NULL) return RS_RET_OUT_OF_MEMORY;
        const char *sep = " ,;\t\r\n";
        size_t count = 0;
        for (const char *p = words; *p;) {
            p += strspn(p, sep);
            const size_t len = strcspn(p, sep);
            if (len != 0) ++count;
            p += len;
        }
        if (count != 0) {
            suites = calloc(count + 1, sizeof(*suites));
            if (suites == NULL) {
                free(words);
                return RS_RET_OUT_OF_MEMORY;
            }
        }
        char *cursor = NULL;
        size_t i = 0;
        for (char *word = strtok_r(words, sep, &cursor); word != NULL; word = strtok_r(NULL, sep, &cursor)) {
            const int id = mbedtls_ssl_get_ciphersuite_id(word);
            if (id == 0) {
                LogError(0, RS_RET_VALUE_NOT_SUPPORTED, "mbedtls: unknown cipher suite '%s'", word);
                free(suites);
                free(words);
                return RS_RET_VALUE_NOT_SUPPORTED;
            }
            suites[i++] = id;
        }
        free(words);
    }
    free(s->anzCipherSuites);
    s->anzCipherSuites = suites;
    return RS_RET_OK;
}

void mbed_policy_register(nsd_if_t *iface) {
    iface->SetMode = mbed_policy_set_mode;
    iface->SetAuthMode = mbed_policy_set_auth;
    iface->SetPermitExpiredCerts = mbed_policy_set_expired;
    iface->SetPermPeers = mbed_policy_set_peers;
    iface->SetCheckExtendedKeyUsage = mbed_policy_set_eku;
    iface->SetPrioritizeSAN = mbed_policy_set_san;
    iface->SetTlsVerifyDepth = mbed_policy_set_depth;
    iface->SetTlsCAFile = mbed_policy_set_ca;
    iface->SetTlsCRLFile = mbed_policy_set_crl;
    iface->SetTlsCertFile = mbed_policy_set_cert;
    iface->SetTlsKeyFile = mbed_policy_set_key;
    iface->SetTlsCAExtraFiles = mbed_policy_set_extra_ca;
    iface->SetRemoteSNI = mbed_policy_set_sni;
    iface->SetTlsRevocationCheck = mbed_policy_set_ocsp;
    iface->SetGnutlsPriorityString = mbed_policy_set_ciphers;
}

/* Called on a new session. Its normal destructor owns any partial copies. */
rsRetVal mbed_policy_inherit(nsd_mbedtls_t *child, const nsd_mbedtls_t *listener) {
    child->iMode = listener->iMode;
    child->authMode = listener->authMode;
    child->dataTypeCheck = listener->dataTypeCheck;
    child->bSANpriority = listener->bSANpriority;
    child->permitExpiredCerts = listener->permitExpiredCerts;
    child->DrvrVerifyDepth = listener->DrvrVerifyDepth;
    child->pPermPeers = listener->pPermPeers;
    if (listener->anzCipherSuites != NULL) {
        size_t n = 0;
        while (listener->anzCipherSuites[n] != 0) ++n;
        child->anzCipherSuites = calloc(n + 1, sizeof(int));
        if (child->anzCipherSuites == NULL) return RS_RET_OUT_OF_MEMORY;
        memcpy(child->anzCipherSuites, listener->anzCipherSuites, n * sizeof(int));
    }
    rsRetVal status = replace_path(&child->pszCAFile, listener->pszCAFile);
    if (status == RS_RET_OK) status = replace_path(&child->pszCRLFile, listener->pszCRLFile);
    if (status == RS_RET_OK) status = replace_path(&child->pszCertFile, listener->pszCertFile);
    if (status == RS_RET_OK) status = replace_path(&child->pszKeyFile, listener->pszKeyFile);
    return status;
}

/* ASN.1 names are byte spans. Only convert a complete identity to a C string
 * after checking its full length. The ACL matcher borrows that string. */
static rsRetVal match_name(const nsd_mbedtls_t *s, const mbedtls_x509_buf *value, int *matched) {
    char *text;
    rsRetVal status;
    if (value->p == NULL || value->len == 0) return RS_RET_OK;
    if (memchr(value->p, 0, value->len) != NULL) return RS_RET_CERT_INVALID_DN;
    if (*matched) return RS_RET_OK;
    text = strndup((const char *)value->p, value->len);
    if (text == NULL) return RS_RET_OUT_OF_MEMORY;
    status = nsd_tls_match_name(mbed_policy_net(), s->pPermPeers, s->pszConnectHost, (const uchar *)text, matched);
    free(text);
    return status;
}

static int peer_name_allowed(const nsd_mbedtls_t *s, const mbedtls_x509_crt *cert) {
    const mbedtls_x509_sequence *san;
    const mbedtls_x509_name *attribute;
    int matched = 0;
    int first_cn = 1;
    int have_san;
#if MBEDTLS_VERSION_MAJOR < 3
    have_san = (cert->ext_types & MBEDTLS_X509_EXT_SUBJECT_ALT_NAME) != 0;
#elif MBEDTLS_VERSION_NUMBER < 0x03020000
    /* Mbed TLS 3.1 hides the extension mask and predates the public getter. */
    have_san = (cert->MBEDTLS_PRIVATE(ext_types) & MBEDTLS_X509_EXT_SUBJECT_ALT_NAME) != 0;
#else
    have_san = mbedtls_x509_crt_has_ext_type(cert, MBEDTLS_X509_EXT_SUBJECT_ALT_NAME);
#endif
    for (san = &cert->subject_alt_names; san != NULL; san = san->next) {
        if (san->buf.tag == (MBEDTLS_ASN1_CONTEXT_SPECIFIC | MBEDTLS_X509_SAN_DNS_NAME) &&
            match_name(s, &san->buf, &matched) != RS_RET_OK) {
            return 0;
        }
    }
    if (matched || (s->bSANpriority && have_san)) return matched;

    /* For CN fallback rsyslog compares the first CN, but every CN examined
     * for this fallback must have an unambiguous length. */
    for (attribute = &cert->subject; attribute != NULL; attribute = attribute->next) {
        if (MBEDTLS_OID_CMP(MBEDTLS_OID_AT_CN, &attribute->oid) != 0) continue;
        if (first_cn) {
            if (match_name(s, &attribute->val, &matched) != RS_RET_OK) return 0;
            first_cn = 0;
        } else if (attribute->val.p != NULL && memchr(attribute->val.p, 0, attribute->val.len) != NULL) {
            return 0;
        }
    }
    return matched;
}

/* Generate one digest at most once per algorithm. Builds which disable
 * SHA-1 can therefore authenticate a peer configured with a SHA-256 pin. */
static int match_fingerprint(const nsd_mbedtls_t *s,
                             const mbedtls_x509_crt *cert,
                             mbedtls_md_type_t algorithm,
                             const char *prefix) {
    static const char hex[] = "0123456789ABCDEF";
    unsigned char digest[32];
    char id[sizeof("SHA256") + 3 * sizeof(digest)];
    const size_t prefix_len = strlen(prefix);
    const mbedtls_md_info_t *md;
    const permittedPeers_t *peer;
    size_t i, position = prefix_len;
    for (peer = s->pPermPeers; peer != NULL; peer = peer->pNext) {
        if (strncmp((const char *)peer->pszID, prefix, prefix_len) == 0 && peer->pszID[prefix_len] == ':') break;
    }
    if (peer == NULL) return 0;
    md = mbedtls_md_info_from_type(algorithm);
    if (md == NULL || mbedtls_md_get_size(md) > sizeof(digest)) return 0;
    if (mbedtls_md(md, cert->raw.p, cert->raw.len, digest) != 0) return 0;
    memcpy(id, prefix, prefix_len);
    for (i = 0; i < mbedtls_md_get_size(md); ++i) {
        id[position++] = ':';
        id[position++] = hex[digest[i] >> 4];
        id[position++] = hex[digest[i] & 15];
    }
    id[position] = '\0';
    for (; peer != NULL; peer = peer->pNext) {
        if (strcmp(id, (const char *)peer->pszID) == 0) return 1;
    }
    return 0;
}

static int verify_certificate(void *context, mbedtls_x509_crt *cert, int depth, uint32_t *flags) {
    nsd_mbedtls_t *s = context;
    const int limit = s->DrvrVerifyDepth == 0 ? 5 : s->DrvrVerifyDepth;
    if (depth > limit) {
        *flags |= MBEDTLS_X509_BADCERT_OTHER;
        return 0;
    }
    if (depth != 0) return 0;
    s->peerLeafSeen = 1;
    if ((*flags & MBEDTLS_X509_BADCERT_EXPIRED) != 0 && s->permitExpiredCerts != MBEDTLS_EXPIRED_DENY) {
        if (s->permitExpiredCerts == MBEDTLS_EXPIRED_WARN) {
            LogMsg(0, RS_RET_NO_ERRCODE, LOG_WARNING,
                   "mbedtls: expired peer certificate accepted by PermitExpiredCerts");
        }
        *flags &= ~MBEDTLS_X509_BADCERT_EXPIRED;
    }
    if (s->authMode == MBEDTLS_AUTH_CERTNAME && !peer_name_allowed(s, cert)) {
        LogError(0, RS_RET_CERT_INVALID_DN, "mbedtls: peer name not authorized");
        *flags |= MBEDTLS_X509_BADCERT_CN_MISMATCH;
    }
    if (s->authMode == MBEDTLS_AUTH_CERTFINGERPRINT && !match_fingerprint(s, cert, MBEDTLS_MD_SHA256, "SHA256") &&
        !match_fingerprint(s, cert, MBEDTLS_MD_SHA1, "SHA1")) {
        LogError(0, RS_RET_INVALID_FINGERPRINT, "mbedtls: peer fingerprint is unknown");
        *flags |= MBEDTLS_X509_BADCERT_OTHER;
    }
    return 0;
}

static int parse_key(nsd_mbedtls_t *s, const char *file) {
#if MBEDTLS_VERSION_MAJOR == 3
    return mbedtls_pk_parse_keyfile(&s->pkey, file, NULL, mbedtls_ctr_drbg_random, &s->ctr_drbg);
#else
    return mbedtls_pk_parse_keyfile(&s->pkey, file, NULL);
#endif
}

static rsRetVal load_credentials(nsd_mbedtls_t *s, const glbl_if_t *globals) {
    const uchar *ca = s->pszCAFile ? s->pszCAFile : globals->GetDfltNetstrmDrvrCAF(runConf);
    const uchar *crl = s->pszCRLFile ? s->pszCRLFile : globals->GetDfltNetstrmDrvrCRLF(runConf);
    const uchar *key = s->pszKeyFile ? s->pszKeyFile : globals->GetDfltNetstrmDrvrKeyFile(runConf);
    const uchar *cert = s->pszCertFile ? s->pszCertFile : globals->GetDfltNetstrmDrvrCertFile(runConf);
    char reason[160];
    int rc = 0;
    if (ca != NULL) rc = mbedtls_x509_crt_parse_file(&s->cacert, (const char *)ca);
    if (rc == 0 && crl != NULL) rc = mbedtls_x509_crl_parse_file(&s->crl, (const char *)crl);
    if (rc == 0 && key != NULL) rc = parse_key(s, (const char *)key);
    if (rc == 0 && cert != NULL) rc = mbedtls_x509_crt_parse_file(&s->srvcert, (const char *)cert);
    if (rc == 0 && key != NULL && cert != NULL) {
        rc = mbedtls_ssl_conf_own_cert(&s->conf, &s->srvcert, &s->pkey);
    }
    if (rc != 0) {
        mbedtls_strerror(rc, reason, sizeof(reason));
        LogError(0, RS_RET_CONFIG_ERROR, "nsd mbedtls: error parsing crypto config: %s (%d)", reason, rc);
        return RS_RET_CONFIG_ERROR;
    }
    mbedtls_ssl_conf_ca_chain(&s->conf, ca == NULL ? NULL : &s->cacert, crl == NULL ? NULL : &s->crl);
    return RS_RET_OK;
}

#if defined(MBEDTLS_SSL_PROTO_TLS1_3)
static pthread_once_t version_warning_once = PTHREAD_ONCE_INIT;

static void warn_tls_version(void) {
    LogMsg(0, RS_RET_NO_ERRCODE, LOG_WARNING,
           "mbedtls netstream driver: limiting TLS protocol version to TLS 1.2 for interoperability");
}
#endif

rsRetVal mbed_policy_configure(nsd_mbedtls_t *s, const glbl_if_t *globals) {
    int auth = MBEDTLS_SSL_VERIFY_NONE;
    s->peerLeafSeen = 0;
    rsRetVal status = load_credentials(s, globals);
    if (status != RS_RET_OK) return status;
#if defined(MBEDTLS_SSL_PROTO_TLS1_3)
    if (MBEDTLS_VERSION_NUMBER < 0x03060100 || s->authMode == MBEDTLS_AUTH_CERTANON ||
        s->authMode == MBEDTLS_AUTH_CERTVALID) {
        mbedtls_ssl_conf_max_tls_version(&s->conf, MBEDTLS_SSL_VERSION_TLS1_2);
        pthread_once(&version_warning_once, warn_tls_version);
    }
#endif
    if (s->authMode != MBEDTLS_AUTH_CERTANON) {
        /* OPTIONAL permits rsyslog to ignore only the EKU error if disabled.
         * All surviving errors are checked before the transport is authorized. */
        auth = s->dataTypeCheck == MBEDTLS_PURPOSE ? MBEDTLS_SSL_VERIFY_REQUIRED : MBEDTLS_SSL_VERIFY_OPTIONAL;
        mbedtls_ssl_conf_verify(&s->conf, verify_certificate, s);
    }
    mbedtls_ssl_conf_authmode(&s->conf, auth);
    if (s->anzCipherSuites != NULL) mbedtls_ssl_conf_ciphersuites(&s->conf, s->anzCipherSuites);
    return RS_RET_OK;
}

rsRetVal mbed_policy_check_authorized(nsd_mbedtls_t *s) {
    uint32_t flags;
    char detail[512];
    int rc;
    if (s->authMode == MBEDTLS_AUTH_CERTANON) return RS_RET_OK;
    flags = mbedtls_ssl_get_verify_result(&s->ssl);
    if (!s->peerLeafSeen) flags |= MBEDTLS_X509_BADCERT_MISSING;
    if (s->dataTypeCheck == MBEDTLS_NONE) flags &= ~MBEDTLS_X509_BADCERT_EXT_KEY_USAGE;
    if (flags == 0) return RS_RET_OK;
    rc = mbedtls_x509_crt_verify_info(detail, sizeof(detail), "", flags);
    LogError(0, RS_RET_CERT_INVALID, "mbedtls: X509 - Certificate verification failed: %s (flags %#x)",
             rc >= 0 ? detail : "verification details unavailable", (unsigned)flags);
    return RS_RET_CERT_INVALID;
}
