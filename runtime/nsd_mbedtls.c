/* SPDX-License-Identifier: Apache-2.0 */
/* Mbed TLS backend for rsyslog's network stream interface.
 * Copyright 2026 Rainer Gerhards and Adiscon GmbH.
 *
 * Concurrency & Locking
 * Each netstream owns one TCP transport and one Mbed TLS session. Its caller
 * serializes I/O and destruction. The listener supplies configuration to a new
 * stream; TLS library contexts and sockets always belong to individual streams.
 */
#include "config.h"
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <mbedtls/error.h>
#include <mbedtls/version.h>
#if MBEDTLS_VERSION_MAJOR >= 4
    #include <psa/crypto.h>
#endif
#include "rsyslog.h"
#include "syslogd-types.h"
#include "module-template.h"
#include "nsd_ptcp.h"
#include "nsd_mbedtls.h"
#include "rsconf.h"
#include "net.h"
#include "nsd_mbedtls_policy.h"

MODULE_TYPE_LIB
MODULE_TYPE_KEEP
DEFobjStaticHelpers;
DEFobjCurrIf(nsd_ptcp);
DEFobjCurrIf(glbl);
DEFobjCurrIf(net);

const net_if_t *mbed_policy_net(void) {
    return &net;
}

static nsd_mbedtls_t *streamOf(nsd_t *driver) {
    nsd_mbedtls_t *stream = (nsd_mbedtls_t *)(void *)driver;
    ISOBJ_TYPE_assert(stream, nsd_mbedtls);
    return stream;
}

static rsRetVal tlsError(rsRetVal status, int code) {
    char text[256];
    mbedtls_strerror(code, text, sizeof(text));
    LogError(0, status, "Mbed TLS Error: %d - %s", code, text);
    return status;
}

static rsRetVal setupTls(nsd_mbedtls_t *stream, int role);
#include "nsd_mbedtls_io.h"

BEGINobjConstruct(nsd_mbedtls)
    pThis->sock = -1;
    pThis->permitExpiredCerts = MBEDTLS_EXPIRED_DENY;
    mbedtls_ssl_config_init(&pThis->conf);
    mbedtls_ssl_init(&pThis->ssl);
    mbedtls_pk_init(&pThis->pkey);
    mbedtls_x509_crl_init(&pThis->crl);
    mbedtls_x509_crt_init(&pThis->srvcert);
    mbedtls_x509_crt_init(&pThis->cacert);
#if MBEDTLS_VERSION_MAJOR < 4
    mbedtls_entropy_init(&pThis->entropy);
    mbedtls_ctr_drbg_init(&pThis->ctr_drbg);
#endif
ENDobjConstruct(nsd_mbedtls)

BEGINobjDestruct(nsd_mbedtls)
    CODESTARTobjDestruct(nsd_mbedtls);
    if (pThis->state == MBED_STREAM_AUTHORIZED || pThis->state == MBED_STREAM_PEER_CLOSED) {
        /* Best effort. The object is retiring and cannot register a retry. */
        pThis->nonblockingIo = 1;
        (void)mbedtls_ssl_close_notify(&pThis->ssl);
    }
    disconnectTls(pThis);
    mbedtls_ssl_free(&pThis->ssl);
    mbedtls_ssl_config_free(&pThis->conf);
    mbedtls_x509_crl_free(&pThis->crl);
    mbedtls_x509_crt_free(&pThis->cacert);
    mbedtls_x509_crt_free(&pThis->srvcert);
    mbedtls_pk_free(&pThis->pkey);
#if MBEDTLS_VERSION_MAJOR < 4
    mbedtls_ctr_drbg_free(&pThis->ctr_drbg);
    mbedtls_entropy_free(&pThis->entropy);
#endif
    free(pThis->pszConnectHost);
    free(pThis->anzCipherSuites);
    free((void *)pThis->pszCAFile);
    free((void *)pThis->pszCertFile);
    free((void *)pThis->pszKeyFile);
    free((void *)pThis->pszCRLFile);
    if (pThis->pTcp != NULL) nsd_ptcp.Destruct(&pThis->pTcp);
ENDobjDestruct(nsd_mbedtls)

static rsRetVal createStream(nsd_t **result) {
    nsd_mbedtls_t *stream;
    rsRetVal status = nsd_mbedtlsConstruct(&stream);
    if (status != RS_RET_OK) return status;
    status = nsd_ptcp.Construct(&stream->pTcp);
    if (status == RS_RET_OK)
        *result = (nsd_t *)(void *)stream;
    else
        nsd_mbedtlsDestruct(&stream);
    return status;
}

static rsRetVal destroyStream(nsd_t **driver) {
    nsd_mbedtls_t *stream = streamOf(*driver);
    rsRetVal status = nsd_mbedtlsDestruct(&stream);
    *driver = NULL;
    return status;
}

static rsRetVal setupTls(nsd_mbedtls_t *stream, int role) {
    int code;
    rsRetVal status = nsd_ptcp.GetSock(stream->pTcp, &stream->sock);
    if (status != RS_RET_OK) return status;
    code = mbedtls_ssl_config_defaults(&stream->conf, role, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
    if (code != 0) return tlsError(RS_RET_CONFIG_ERROR, code);
#if MBEDTLS_VERSION_MAJOR < 4
    static const unsigned char application[] = "rsyslog lmnsd_mbedtls";
    code = mbedtls_ctr_drbg_seed(&stream->ctr_drbg, mbedtls_entropy_func, &stream->entropy, application,
                                 sizeof(application) - 1);
    if (code != 0) return tlsError(RS_RET_CONFIG_ERROR, code);
    mbedtls_ssl_conf_rng(&stream->conf, mbedtls_ctr_drbg_random, &stream->ctr_drbg);
#endif
    status = mbed_policy_configure(stream, &glbl);
    if (status != RS_RET_OK) return status;
    code = mbedtls_ssl_setup(&stream->ssl, &stream->conf);
    if (code != 0) return tlsError(RS_RET_CONFIG_ERROR, code);
    if (role == MBEDTLS_SSL_IS_CLIENT) {
        /* Configured rsyslog permitted peers can differ from the TCP hostname.
         * The verification policy checks that identity before enabling I/O. */
        code = mbedtls_ssl_set_hostname(&stream->ssl, NULL);
        if (code != 0) return tlsError(RS_RET_CONFIG_ERROR, code);
    }
    mbedtls_ssl_set_bio(&stream->ssl, stream, writeTransport, readTransport, NULL);
    stream->state = MBED_STREAM_HANDSHAKE;
    return RS_RET_OK;
}

static rsRetVal connectStream2(nsd_t *driver, const nsd_connect_params_t *params) {
    nsd_mbedtls_t *stream = streamOf(driver);
    rsRetVal status = nsd_ptcp.Connect2(stream->pTcp, params);
    if (status != RS_RET_OK) return status;
    if (!stream->iMode) {
        stream->state = MBED_STREAM_PLAIN;
        return RS_RET_OK;
    }
    stream->pszConnectHost = (uchar *)strdup((const char *)params->host);
    if (stream->pszConnectHost == NULL) return RS_RET_OUT_OF_MEMORY;
    status = setupTls(stream, MBEDTLS_SSL_IS_CLIENT);
    if (status != RS_RET_OK) return status;
    unsigned direction;
    status = authorizeStream(stream, &direction);
    /* The NSD Connect interface has no readiness output. Subsequent I/O will
     * resume a pending handshake before accessing its caller's buffer. */
    return status == RS_RET_RETRY ? RS_RET_OK : status;
}

static rsRetVal connectStream(nsd_t *driver, int family, uchar *port, uchar *host, char *device) {
    const nsd_connect_params_t params = {NSD_CONNECT_PARAMS_VERSION, family, port, host, device, NULL, NULL, 0};
    return connectStream2(driver, &params);
}

static rsRetVal acceptStream(nsd_t *driver, nsd_t **result, char *info) {
    nsd_mbedtls_t *listener = streamOf(driver);
    nsd_t *tcp = NULL;
    rsRetVal status = nsd_ptcp.AcceptConnReq(listener->pTcp, &tcp, info);
    if (status != RS_RET_OK) return status;
    nsd_mbedtls_t *child;
    status = nsd_mbedtlsConstruct(&child);
    if (status != RS_RET_OK) {
        nsd_ptcp.Destruct(&tcp);
        return status;
    }
    child->pTcp = tcp;
    if (listener->iMode) {
        status = mbed_policy_inherit(child, listener);
        child->state = MBED_STREAM_PENDING_SERVER;
    } else {
        child->state = MBED_STREAM_PLAIN;
    }
    if (status != RS_RET_OK) {
        nsd_mbedtlsDestruct(&child);
        return status;
    }
    /* tcpsrv finishes configuring the accepted stream before handing it to
     * a worker. Bind the TLS configuration on its first I/O, when borrowed
     * options are stable and the event loop can honor either WANT direction. */
    *result = (nsd_t *)(void *)child;
    return RS_RET_OK;
}

static rsRetVal receiveStream(nsd_t *driver, uchar *buffer, ssize_t *size, int *oserr, unsigned *direction) {
    nsd_mbedtls_t *stream = streamOf(driver);
    if (stream->iMode) return receiveTls(stream, buffer, size, oserr, direction);
    return nsd_ptcp.Rcv(stream->pTcp, buffer, size, oserr, direction);
}

static rsRetVal sendStream(nsd_t *driver, uchar *buffer, ssize_t *size) {
    nsd_mbedtls_t *stream = streamOf(driver);
    if (stream->iMode) return sendTls(stream, buffer, size);
    return nsd_ptcp.Send(stream->pTcp, buffer, size);
}

static rsRetVal abortStream(nsd_t *driver) {
    nsd_mbedtls_t *stream = streamOf(driver);
    disconnectTls(stream);
    return nsd_ptcp.Abort(stream->pTcp);
}

static rsRetVal checkStream(nsd_t *driver) {
    nsd_mbedtls_t *stream = streamOf(driver);
    rsRetVal status = nsd_ptcp.CheckConnection(stream->pTcp);
    if (status != RS_RET_OK) disconnectTls(stream);
    return status;
}

/* TCP owns the descriptor, addressing and socket options in both modes. */
static rsRetVal getSocket(nsd_t *s, int *value) {
    return nsd_ptcp.GetSock(streamOf(s)->pTcp, value);
}
static rsRetVal setSocket(nsd_t *s, int value) {
    return nsd_ptcp.SetSock(streamOf(s)->pTcp, value);
}
static rsRetVal getAddress(nsd_t *s, struct sockaddr_storage **value) {
    return nsd_ptcp.GetRemAddr(streamOf(s)->pTcp, value);
}
static rsRetVal getHostname(nsd_t *s, uchar **value) {
    return nsd_ptcp.GetRemoteHName(streamOf(s)->pTcp, value);
}
static rsRetVal getIP(nsd_t *s, prop_t **value) {
    return nsd_ptcp.GetRemoteIP(streamOf(s)->pTcp, value);
}
static rsRetVal getPort(nsd_t *s, int *value) {
    return nsd_ptcp.GetRemotePort(streamOf(s)->pTcp, value);
}
static rsRetVal enableKeepAlive(nsd_t *s) {
    return nsd_ptcp.EnableKeepAlive(streamOf(s)->pTcp);
}
static rsRetVal setKeepAliveInterval(nsd_t *s, int value) {
    return nsd_ptcp.SetKeepAliveIntvl(streamOf(s)->pTcp, value);
}
static rsRetVal setKeepAliveTime(nsd_t *s, int value) {
    return nsd_ptcp.SetKeepAliveTime(streamOf(s)->pTcp, value);
}
static rsRetVal setKeepAliveProbes(nsd_t *s, int value) {
    return nsd_ptcp.SetKeepAliveProbes(streamOf(s)->pTcp, value);
}
static rsRetVal setUserTimeout(nsd_t *s, int value) {
    return nsd_ptcp.SetTcpUserTimeout(streamOf(s)->pTcp, value);
}

BEGINobjQueryInterface(nsd_mbedtls)
    if (pIf->ifVersion != nsdCURR_IF_VERSION) return RS_RET_INTERFACE_NOT_SUPPORTED;
    pIf->Construct = createStream;
    pIf->Destruct = destroyStream;
    pIf->LstnInit = nsd_ptcp.LstnInit;
    pIf->FmtRemotePortStr = nsd_ptcp.FmtRemotePortStr;
    pIf->AcceptConnReq = acceptStream;
    pIf->Connect = connectStream;
    pIf->Connect2 = connectStream2;
    pIf->Rcv = receiveStream;
    pIf->Send = sendStream;
    pIf->Abort = abortStream;
    pIf->CheckConnection = checkStream;
    pIf->GetSock = getSocket;
    pIf->SetSock = setSocket;
    pIf->GetRemAddr = getAddress;
    pIf->GetRemoteHName = getHostname;
    pIf->GetRemoteIP = getIP;
    pIf->GetRemotePort = getPort;
    pIf->EnableKeepAlive = enableKeepAlive;
    pIf->SetKeepAliveTime = setKeepAliveTime;
    pIf->SetKeepAliveIntvl = setKeepAliveInterval;
    pIf->SetKeepAliveProbes = setKeepAliveProbes;
    pIf->SetTcpUserTimeout = setUserTimeout;
    mbed_policy_register(pIf);
ENDobjQueryInterface(nsd_mbedtls)

BEGINObjClassInit(nsd_mbedtls, 1, OBJ_IS_LOADABLE_MODULE)
    CHKiRet(objUse(nsd_ptcp, LM_NSD_PTCP_FILENAME));
    CHKiRet(objUse(net, LM_NET_FILENAME));
    CHKiRet(objUse(glbl, CORE_COMPONENT));
#if MBEDTLS_VERSION_MAJOR >= 4
    if (psa_crypto_init() != PSA_SUCCESS) {
        LogError(0, RS_RET_ERR, "mbedtls: cannot initialize PSA crypto");
        ABORT_FINALIZE(RS_RET_ERR);
    }
#endif
ENDObjClassInit(nsd_mbedtls)

BEGINObjClassExit(nsd_mbedtls, OBJ_IS_LOADABLE_MODULE)
    objRelease(glbl, CORE_COMPONENT);
    objRelease(net, LM_NET_FILENAME);
    objRelease(nsd_ptcp, LM_NSD_PTCP_FILENAME);
ENDObjClassExit(nsd_mbedtls)

BEGINmodExit
    CODESTARTmodExit nsd_mbedtlsClassExit();
ENDmodExit

BEGINqueryEtryPt
    CODESTARTqueryEtryPt CODEqueryEtryPt_STD_LIB_QUERIES
ENDqueryEtryPt

BEGINmodInit()
    CODESTARTmodInit;
    *ipIFVersProvided = CURR_MOD_IF_VERSION;
    CHKiRet(nsd_mbedtlsClassInit(pModInfo));
ENDmodInit
