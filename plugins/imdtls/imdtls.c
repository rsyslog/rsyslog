/* SPDX-License-Identifier: Apache-2.0 */

/**
 * The dtls input module, uses OpenSSL as library to implement DTLS.
 *
 * \author  Andre Lorbach <alorbach@adiscon.com>
 *
 * Concurrency & Locking:
 * - runInput() starts one thread per listener. That thread alone works on the
 *   listener's client table (dtlsClients), its SSL sessions and their sockets,
 *   so they need no lock.
 * - Sessions are accepted, read and cleaned up on that thread, also when the
 *   peer sends close_notify, a session times out or the input stops.
 * - On shutdown runInput() wakes the listener threads and joins them before it
 *   closes the listen sockets. freeCnf() runs after that and releases what is
 *   left in the client table together with the instance.
 * - The configuration of an instance is read-only once its thread runs.
 * - The OpenSSL error queue belongs to the thread, not to a session, and
 *   SSL_get_error() also looks at it. Call ERR_clear_error() before each SSL
 *   operation whose result is checked.
 *
 * Copyright (C) 2023 Adiscon GmbH.
 *
 * This file is part of rsyslog.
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
#include "config.h"

#include <signal.h>
#include <stdio.h>
#include <signal.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/errno.h>
#include <poll.h>
#include <assert.h>
#include <time.h>
#include <limits.h>

// --- Include openssl headers as well
#include <openssl/ssl.h>
#include <openssl/x509v3.h>
#include <openssl/err.h>
#if OPENSSL_VERSION_NUMBER >= 0x30000000L && !defined(LIBRESSL_VERSION_NUMBER)
    #include <openssl/bioerr.h>
#endif
#ifndef OPENSSL_NO_ENGINE
    #include <openssl/engine.h>
#endif
// ---

#include "rsyslog.h"
#include "dirty.h"
#include "module-template.h"
#include "cfsysline.h"
#include "msg.h"
#include "errmsg.h"
#include "glbl.h"
#include "srUtils.h"
#include "msg.h"
#include "parser.h"
#include "datetime.h"
#include "net.h"
#include "net_ossl.h"
#include "dtls_authmode.h"
#include "prop.h"
#include "ruleset.h"
#include "statsobj.h"
#include "unicode-helper.h"

MODULE_TYPE_INPUT;
MODULE_TYPE_NOKEEP;
MODULE_CNFNAME("imdtls")

/* defines */
#define MAX_DTLS_CLIENTS 1024
#define MAX_DTLS_MSGSIZE 65536
#define DTLS_LISTEN_PORT "4433"
// 1800 seconds = 30 minutes
#define DTLS_DEFAULT_TIMEOUT 1800
#ifndef O_NOFOLLOW
    #define O_NOFOLLOW 0
#endif

/* Module static data */
DEF_OMOD_STATIC_DATA;
DEFobjCurrIf(glbl) DEFobjCurrIf(datetime) DEFobjCurrIf(prop) DEFobjCurrIf(ruleset) DEFobjCurrIf(statsobj)
    DEFobjCurrIf(net) DEFobjCurrIf(net_ossl)
#define DTLS_MAX_RCVBUF                                                                    \
    8192 /* Maximum DTLS packet is 8192 bytes which fits into Jumbo Frames. If not enabled \
          *  message fragmentation (Ethernet MTU of ~ 1500 bytes) can occur.*/

    /* config settings */
    typedef struct configSettings_s {
    uchar *pszBindRuleset; /* name of Ruleset to bind to */
} configSettings_t;
static configSettings_t cs;

struct dtlsClient_s {
    SSL *sslClient; /* DTSL (SSL) Client */
    time_t lastActivityTime; /* Last Activity Time */
    int clientfd; /* ClientFD */
    int peerVerified; /* post-handshake permitted-peer check completed */
    long verifiedRenegotiations; /* handshake generation covered by peerVerified */
    short pollEvents; /* readiness needed by the handshake */
    int drainPending; /* continue after the per-client read limit */
};

// Use typedef to define a type 'dtlsClient_t' based on 'struct dtlsClient_s'
typedef struct dtlsClient_s dtlsClient_t;

struct instanceConf_s {
    /* Network properties */
    uchar *pszBindAddr; /* Listening IP Address */
    uchar *pszBindPort; /* Port to bind socket to */
    uchar *pszLstnPortFileName; /* file receiving port selected by bind(0) */
    sbool port_file_written;
    int timeout; /* Default timeout for DTLS Sessions */
    /* Common properties */
    uchar *pszBindRuleset; /* name of ruleset to bind to */
    uchar *pszInputName;
    prop_t *pInputName; /* InputName in property format for fast access */
    ruleset_t *pBindRuleset; /* ruleset to bind listener to (use system default if unspecified) */
    sbool bEnableLstn; /* flag to permit disabling of listener in error case */
    statsobj_t *stats; /* listener stats */
    STATSCOUNTER_DEF(ctrSubmit, mutCtrSubmit)
    /* OpenSSL properties */
    uchar *tlscfgcmd; /* OpenSSL Config Command used to override any OpenSSL Settings */
    permittedPeers_t *pPermPeersRoot; /* permitted peers */
    rsRetVal permitted_peers_result;
    int CertVerifyDepth; /* Verify Depth for certificate chains */
    /* Instance Variables */
    char *pszRcvBuf;
    int lenRcvBuf;
    /**< -1: empty, 0: connection closed, 1..NSD_OSSL_MAX_RCVBUF-1: data of that size present */
    int ptrRcvBuf; /**< offset for next recv operation if 0 < lenRcvBuf < NSD_OSSL_MAX_RCVBUF */

    /* OpenSSL and Config Cert vars inside net_ossl_t now */
    net_ossl_t *pNetOssl; /* OSSL shared Config and object vars are here */
    int nClients; /* */
    dtlsClient_t **dtlsClients; /* Array of DTSL (SSL) Clients */
    int sockfd; /* UDP Socket used to bind to */
    struct sockaddr_in server_addr; /* Server Sockaddr */
    int port; /* Server Port as integer */

    int id; /* Thread ID */
    thrdInfo_t *pThrd; /* Thread Instance Info */
    pthread_t tid; /* the instances thread ID */
    int workerStarted;

    struct instanceConf_s *next;
    struct instanceConf_s *prev;
};

/* config variables */
struct modConfData_s {
    rsconf_t *pConf; /* our overall config object */
    instanceConf_t *root, *tail;
    uchar *pszBindRuleset; /* default name of Ruleset to bind to */
    AuthMode drvrAuthMode; /* authenticate peer if no other name given */
};

static modConfData_t *loadModConf = NULL; /* modConf ptr to use for the current load process */
static modConfData_t *runModConf = NULL; /* modConf ptr to use for the current load process */

static prop_t *pInputName = NULL;

/* module-global parameters */
static struct cnfparamdescr modpdescr[] = {
    {"ruleset", eCmdHdlrGetWord, 0},
    {"tls.authmode", eCmdHdlrString, 0},
};
static struct cnfparamblk modpblk = {CNFPARAMBLK_VERSION, sizeof(modpdescr) / sizeof(struct cnfparamdescr), modpdescr};

/* input instance parameters */
static struct cnfparamdescr inppdescr[] = {{"port", eCmdHdlrString, CNFPARAM_REQUIRED},
                                           {"address", eCmdHdlrString, 0},
                                           {"listenportfilename", eCmdHdlrString, 0},
                                           {"timeout", eCmdHdlrPositiveInt, 0},
                                           {"name", eCmdHdlrString, 0},
                                           {"ruleset", eCmdHdlrString, 0},
                                           {"tls.permittedpeer", eCmdHdlrArray, 0},
                                           {"tls.authmode", eCmdHdlrString, 0},
                                           {"tls.cacert", eCmdHdlrString, 0},
                                           {"tls.mycert", eCmdHdlrString, 0},
                                           {"tls.myprivkey", eCmdHdlrString, 0},
                                           {"tls.tlscfgcmd", eCmdHdlrString, 0}};
static struct cnfparamblk inppblk = {CNFPARAMBLK_VERSION, sizeof(inppdescr) / sizeof(struct cnfparamdescr), inppdescr};
#include "im-helper.h" /* must be included AFTER the type definitions! */

/* create input instance, set default parameters, and
 * add it to the list of instances.
 */
static rsRetVal createInstance(instanceConf_t **pinst) {
    instanceConf_t *inst;
    DEFiRet;
    CHKmalloc(inst = malloc(sizeof(instanceConf_t)));
    inst->next = NULL;
    inst->prev = NULL;

    inst->pszBindAddr = NULL;
    inst->pszBindPort = NULL;
    inst->pszLstnPortFileName = NULL;
    inst->port_file_written = 0;
    inst->timeout = 1800;
    inst->pszBindRuleset = loadModConf->pszBindRuleset;
    inst->pszInputName = NULL;
    inst->pInputName = NULL;
    inst->pBindRuleset = NULL;
    inst->bEnableLstn = 0;
    inst->workerStarted = 0;

    inst->tlscfgcmd = NULL;
    inst->pPermPeersRoot = NULL;
    inst->permitted_peers_result = RS_RET_OK;
    inst->CertVerifyDepth = 2;
    inst->pszRcvBuf = NULL;
    inst->lenRcvBuf = -1;
    inst->ptrRcvBuf = 0;
    inst->pNetOssl = NULL;
    inst->nClients = 0;
    inst->dtlsClients = NULL;
    inst->sockfd = -1;
    memset(&inst->server_addr, 0, sizeof(inst->server_addr));
    inst->port = 0;
    inst->id = 0;
    inst->pThrd = NULL;
    memset(&inst->tid, 0, sizeof(inst->tid));

    /* node created, let's add to config */
    if (loadModConf->tail == NULL) {
        loadModConf->tail = loadModConf->root = inst;
    } else {
        loadModConf->tail->next = inst;
        loadModConf->tail = inst;
    }

    // Construct pNetOssl helper
    CHKiRet(net_ossl.Construct(&inst->pNetOssl));
    inst->pNetOssl->authMode = loadModConf->drvrAuthMode;

    *pinst = inst;
finalize_it:
    RETiRet;
}


/* function to generate an error message if the ruleset cannot be found */
static inline void std_checkRuleset_genErrMsg(__attribute__((unused)) modConfData_t *modConf, instanceConf_t *inst) {
    LogError(0, NO_ERRCODE,
             "imdtls[%s]: ruleset '%s' not found - "
             "using default ruleset instead",
             inst->pszBindPort, inst->pszBindRuleset);
}

static void DTLSCloseSocket(instanceConf_t *inst) {
    DBGPRINTF("imdtls: DTLSCloseSocket for %s:%d\n", inst->pszBindAddr, inst->port);
    if (inst->sockfd >= 0) {
        close(inst->sockfd);
        inst->sockfd = -1;
    }
}

static rsRetVal writeListenPortFile(instanceConf_t *const inst) {
    struct sockaddr_in sa = {0};
    socklen_t salen = sizeof(sa);
    char portBuf[32];
    int fd = -1;
    int len;
    ssize_t wr;
    DEFiRet;

    if (inst->pszLstnPortFileName == NULL) FINALIZE;

    if (getsockname(inst->sockfd, (struct sockaddr *)&sa, &salen) != 0) {
        LogError(errno, RS_RET_IO_ERROR, "imdtls: listenPortFileName: could not determine bound UDP port");
        ABORT_FINALIZE(RS_RET_IO_ERROR);
    }
    if (salen < sizeof(sa) || sa.sin_family != AF_INET) {
        LogError(0, RS_RET_ERR, "imdtls: listenPortFileName: unexpected bound UDP socket address");
        ABORT_FINALIZE(RS_RET_ERR);
    }
    inst->port = ntohs(sa.sin_port);
    inst->server_addr.sin_port = sa.sin_port;

    len = snprintf(portBuf, sizeof(portBuf), "%u", (unsigned)inst->port);
    if (len < 0 || (size_t)len >= sizeof(portBuf)) {
        LogError(0, RS_RET_ERR, "imdtls: listenPortFileName: internal port formatting error");
        ABORT_FINALIZE(RS_RET_ERR);
    }
    fd = open((const char *)inst->pszLstnPortFileName, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600);
    if (fd == -1) {
        LogError(errno, RS_RET_IO_ERROR, "imdtls: listenPortFileName: error while trying to open file");
        ABORT_FINALIZE(RS_RET_IO_ERROR);
    }
    inst->port_file_written = 1;
    for (int off = 0; off < len;) {
        wr = write(fd, portBuf + off, (size_t)(len - off));
        if (wr < 0) {
            if (errno == EINTR) continue;
            LogError(errno, RS_RET_IO_ERROR, "imdtls: listenPortFileName: error while trying to write file");
            ABORT_FINALIZE(RS_RET_IO_ERROR);
        }
        off += (int)wr;
    }
    if (close(fd) != 0) {
        fd = -1;
        LogError(errno, RS_RET_IO_ERROR, "imdtls: listenPortFileName: error while trying to close file");
        ABORT_FINALIZE(RS_RET_IO_ERROR);
    }
    fd = -1;

finalize_it:
    if (fd != -1) close(fd);
    RETiRet;
}

static rsRetVal DTLSCreateSocket(instanceConf_t *inst) {
    DEFiRet;
    int optval = 1;
    int flags;

    struct in_addr ip_struct;
    DBGPRINTF("imdtls: DTLSCreateSocket for %s:%d\n", inst->pszBindAddr, inst->port);

    // Create UDP Socket
    inst->sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (inst->sockfd < 0) {
        LogError(0, NO_ERRCODE,
                 "imdtls: Unable to create DTLS listener,"
                 " failed to create socket, "
                 " ignoring port %d bind-address %s.",
                 inst->port, inst->pszBindAddr);
        ABORT_FINALIZE(RS_RET_ERR);
    }
    /* Per-client sockets later bind to the listener port, so the listener
     * needs SO_REUSEADDR/SO_REUSEPORT. With port 0, setting them before bind()
     * lets the kernel pick an ephemeral port that another reuse socket of the
     * same user already holds, and both listeners then share the traffic.
     * In that case bind first to get an exclusive port, then set the options.
     */
    if (inst->port != 0) {
        setsockopt(inst->sockfd, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval));
        setsockopt(inst->sockfd, SOL_SOCKET, SO_REUSEPORT, &optval, sizeof(optval));
    }

    // Set NON Blcoking Flags
    flags = fcntl(inst->sockfd, F_GETFL, 0);
    if (flags < 0) {
        LogError(errno, NO_ERRCODE, "imdtls: Unable to query listener socket flags, ignoring port %d bind-address %s.",
                 inst->port, inst->pszBindAddr);
        ABORT_FINALIZE(RS_RET_ERR);
    }
    if (fcntl(inst->sockfd, F_SETFL, flags | O_NONBLOCK) < 0) {
        LogError(errno, NO_ERRCODE,
                 "imdtls: Unable to set listener socket nonblocking mode, ignoring port %d bind-address %s.",
                 inst->port, inst->pszBindAddr);
        ABORT_FINALIZE(RS_RET_ERR);
    }

    // Convert IP Address into numeric
    if (inet_pton(AF_INET, (char *)inst->pszBindAddr, &ip_struct) <= 0) {
        LogError(0, NO_ERRCODE,
                 "imdtls: Unable to create DTLS listener,"
                 " invalid Bind Address, "
                 " ignoring port %d bind-address %s.",
                 inst->port, inst->pszBindAddr);
        ABORT_FINALIZE(RS_RET_ERR);
    }

    // Set Server Address
    memset(&inst->server_addr, 0, sizeof(struct sockaddr_in));
    inst->server_addr.sin_family = AF_INET;
    inst->server_addr.sin_port = htons(inst->port);
    inst->server_addr.sin_addr = ip_struct;

    // Bind UDP Socket
    if (bind(inst->sockfd, (struct sockaddr *)&inst->server_addr, sizeof(struct sockaddr_in)) < 0) {
        LogError(0, NO_ERRCODE,
                 "imdtls: Unable to create DTLS listener,"
                 " unable to bind, %s port %d bind-address %s.",
                 runConf->globals.bRequireAllInputs ? "failing startup for" : "ignoring", inst->port,
                 inst->pszBindAddr);
        ABORT_FINALIZE(RS_RET_ERR);
    }
    if (inst->port == 0) {
        setsockopt(inst->sockfd, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval));
        setsockopt(inst->sockfd, SOL_SOCKET, SO_REUSEPORT, &optval, sizeof(optval));
    }
    CHKiRet(writeListenPortFile(inst));
finalize_it:
    if (iRet != RS_RET_OK) {
        DTLSCloseSocket(inst);
    }
    RETiRet;
}

/* Verify Callback for X509 Certificate validation. Force visibility as this function is not called anywhere but
 *  only used as callback!
 */
static int imdtls_verify_callback(int status, SSL *ssl) {
    DEFiRet;
    X509 *certpeer = NULL;
    instanceConf_t *inst = NULL;

    dbgprintf("imdtls_verify_callback: get SSL [%p]\n", (void *)ssl);
    inst = (instanceConf_t *)SSL_get_ex_data(ssl, 2);

    /* Continue check if certificate verify was valid */
    if (status == 1) {
        if (ssl != NULL && inst != NULL) {
            /* call the actual function based on current auth mode */
            switch (inst->pNetOssl->authMode) {
                case OSSL_AUTH_CERTNAME:
                    /* if we check the name, we must ensure the cert is valid */
                    certpeer = net_ossl.osslGetpeercert(inst->pNetOssl, ssl, NULL);
                    dbgprintf("imdtls_verify_callback: Check peer certname[%p]=%s\n", (void *)ssl,
                              (certpeer != NULL ? "VALID" : "NULL"));
                    CHKiRet(net_ossl.osslChkpeercertvalidity(inst->pNetOssl, ssl, NULL));
                    CHKiRet(net_ossl.osslChkpeername(inst->pNetOssl, certpeer, NULL));
                    break;
                case OSSL_AUTH_CERTFINGERPRINT:
                    certpeer = net_ossl.osslGetpeercert(inst->pNetOssl, ssl, NULL);
                    dbgprintf("imdtls_verify_callback: Check peer fingerprint[%p]=%s\n", (void *)ssl,
                              (certpeer != NULL ? "VALID" : "NULL"));
                    CHKiRet(net_ossl.osslChkpeercertvalidity(inst->pNetOssl, ssl, NULL));
                    CHKiRet(net_ossl.osslPeerfingerprint(inst->pNetOssl, certpeer, NULL));
                    break;
                case OSSL_AUTH_CERTVALID:
                    certpeer = net_ossl.osslGetpeercert(inst->pNetOssl, ssl, NULL);
                    dbgprintf("imdtls_verify_callback: Check peer valid[%p]=%s\n", (void *)ssl,
                              (certpeer != NULL ? "VALID" : "NULL"));
                    CHKiRet(net_ossl.osslChkpeercertvalidity(inst->pNetOssl, ssl, NULL));
                    break;
                case OSSL_AUTH_CERTANON:
                    dbgprintf("imdtls_verify_callback: ANON[%p]\n", (void *)ssl);
                    FINALIZE;
                    break;
                default:
                    break;
            }
        } else {
            LogMsg(0, RS_RET_NO_ERRCODE, LOG_WARNING, "imdtls_verify_callback: MISSING ssl or inst!");
        }
    }
finalize_it:
    X509_free(certpeer);
    if (iRet != RS_RET_OK) {
        DBGPRINTF("imdtls_verify_callback: FAILED\n");
        status = 0;
    }
    return status;
}


static rsRetVal addListner(modConfData_t __attribute__((unused)) * modConf, instanceConf_t *inst) {
    uchar statname[64];
    DEFiRet;
    DBGPRINTF("imdtls: addListner ENTER\n");

    if (!inst->bEnableLstn) {
        DBGPRINTF("imdtls: DTLS Listener not started because it is disabled by config error\n");
        FINALIZE;
    }

    if (runConf->globals.bRequireAllInputs && inst->permitted_peers_result != RS_RET_OK) {
        LogError(0, inst->permitted_peers_result,
                 "imdtls: tls.permittedpeer is not supported by the configured authentication mode; input rejected");
        ABORT_FINALIZE(inst->permitted_peers_result);
    }

    inst->pszInputName = ustrdup((inst->pszInputName == NULL) ? UCHAR_CONSTANT("imdtls") : inst->pszInputName);
    CHKiRet(prop.Construct(&inst->pInputName));
    CHKiRet(prop.SetString(inst->pInputName, inst->pszInputName, ustrlen(inst->pszInputName)));
    CHKiRet(prop.ConstructFinalize(inst->pInputName));

    /* Init defaults */
    if (inst->pszBindPort == NULL) {
        CHKmalloc(inst->pszBindPort = ustrdup((uchar *)DTLS_LISTEN_PORT));
    }

    /* Init SSL Handles! */
    CHKmalloc(inst->dtlsClients = (dtlsClient_t **)calloc(MAX_DTLS_CLIENTS, sizeof(dtlsClient_t *)));
    for (int i = 0; i < MAX_DTLS_CLIENTS; ++i) {
        CHKmalloc(inst->dtlsClients[i] = (dtlsClient_t *)calloc(1, sizeof(dtlsClient_t)));
    }
    inst->nClients = 0;

    /* support statistics gathering */
    CHKiRet(statsobj.Construct(&(inst->stats)));
    snprintf((char *)statname, sizeof(statname), "%s(%s)", inst->pszInputName, inst->pszBindPort);
    statname[sizeof(statname) - 1] = '\0'; /* just to be on the save side... */
    CHKiRet(statsobj.SetName(inst->stats, statname));
    CHKiRet(statsobj.SetOrigin(inst->stats, (uchar *)"imdtls"));
    STATSCOUNTER_INIT(inst->ctrSubmit, inst->mutCtrSubmit);
    CHKiRet(statsobj.AddCounter(inst->stats, UCHAR_CONSTANT("submitted"), ctrType_IntCtr, CTR_FLAG_RESETTABLE,
                                &(inst->ctrSubmit)));
    CHKiRet(statsobj.ConstructFinalize(inst->stats));
    /* end stats counters */

    // Init OpenSSL Context with DTLS_server_method
    CHKiRet(net_ossl.osslCtxInit(inst->pNetOssl, DTLS_method()));

#if OPENSSL_VERSION_NUMBER >= 0x10002000L && !defined(ENABLE_WOLFSSL)
    // Init OpenSSL Cookie Callbacks
    CHKiRet(net_ossl.osslCtxInitCookie(inst->pNetOssl));
#endif
    // Run openssl config commands in Context
#if OPENSSL_VERSION_NUMBER >= 0x10002000L && !defined(LIBRESSL_VERSION_NUMBER) && !defined(ENABLE_WOLFSSL)
    CHKiRet(net_ossl.osslApplyTlscgfcmd(inst->pNetOssl, inst->tlscfgcmd));
#endif

    // Init Socket
    CHKiRet(DTLSCreateSocket(inst));
finalize_it:
    if (iRet != RS_RET_OK) {
        inst->bEnableLstn = 0;
        if (inst->pInputName != NULL) {
            prop.Destruct(&inst->pInputName);
        }
        if (inst->stats != NULL) {
            statsobj.Destruct(&(inst->stats));
        }
        LogError(0, NO_ERRCODE,
                 "DTLS Listener for thread failed to create UDP socket "
                 "for thread %s is not functional!",
                 inst->pszInputName);
    } else {
        DBGPRINTF("imdtls: DTLS Listener for thread %s added\n", inst->pszInputName);
    }
    RETiRet;
}

static rsRetVal processMsg(instanceConf_t *inst, dtlsClient_t *dtlsClient, char *msg, size_t lenMsg) {
    DEFiRet;
    smsg_t *pMsg = NULL;
    prop_t *pProp = NULL;
    BIO *wbio;
    BIO_ADDR *peer_addr;

    /* Get Gentime */
    time_t ttGenTime = 0;
    struct syslogTime stTime;
    datetime.getCurrTime(&stTime, &ttGenTime, TIME_IN_LOCALTIME);

    /* we now create our own message object and submit it to the queue */
    CHKiRet(msgConstructWithTime(&pMsg, &stTime, ttGenTime));
    MsgSetRawMsg(pMsg, msg, lenMsg);
    MsgSetInputName(pMsg, inst->pInputName);
    MsgSetRuleset(pMsg, inst->pBindRuleset);
    MsgSetFlowControlType(pMsg, eFLOWCTL_NO_DELAY);
    pMsg->msgFlags = NEEDS_PARSING | PARSE_HOSTNAME;

    // Obtain Sender from BIO
    wbio = SSL_get_wbio(dtlsClient->sslClient);
    peer_addr = BIO_ADDR_new();
    if (BIO_dgram_get_peer(wbio, peer_addr)) {
        char *pHostname = BIO_ADDR_hostname_string(peer_addr, 1);
        DBGPRINTF("imdtls: processMsg Received message from %s: %s\n", pHostname, msg);
        MsgSetRcvFromStr(pMsg, (uchar *)pHostname, strlen(pHostname), &pProp);
        CHKiRet(prop.Destruct(&pProp));
        OPENSSL_free(pHostname);
    } else {
        DBGPRINTF("imdtls: processMsg Received message from UNKNOWN: %s\n", msg);
    }
    BIO_ADDR_free(peer_addr);

    // Update Activity
    dtlsClient->lastActivityTime = time(NULL);

    // Submit Message
    CHKiRet(submitMsg2(pMsg));
    STATSCOUNTER_INC(inst->ctrSubmit, inst->mutCtrSubmit);
finalize_it:
    RETiRet;
}

static void DTLScleanupSession(instanceConf_t *inst, int idx) {
    if (inst->dtlsClients[idx]->sslClient != NULL) {
        BIO *rbio = SSL_get_rbio(inst->dtlsClients[idx]->sslClient);
        if (rbio) {
            // Close socket FIRST!
            int clientfd = -1;
            BIO_get_fd(rbio, &clientfd);
            if (clientfd != -1) {
                close(clientfd);
            }
        }
        SSL_free(inst->dtlsClients[idx]->sslClient);
        DBGPRINTF("imdtls: DTLScleanupSession Socket/SSL for Client idx (%d) terminated.\n", idx);
    }
    inst->dtlsClients[idx]->sslClient = NULL;
    inst->dtlsClients[idx]->lastActivityTime = 0;
    inst->dtlsClients[idx]->peerVerified = 0;
    inst->dtlsClients[idx]->verifiedRenegotiations = 0;
    inst->dtlsClients[idx]->pollEvents = POLLIN;
    inst->dtlsClients[idx]->drainPending = 0;
}

static int DTLSVerifySession(instanceConf_t *inst, int idx) {
    dtlsClient_t *client = inst->dtlsClients[idx];
    if (!SSL_is_init_finished(client->sslClient)) {
        client->peerVerified = 0;
        return 0;
    }
    long renegotiations = SSL_total_renegotiations(client->sslClient);
    if (client->peerVerified && client->verifiedRenegotiations == renegotiations) {
        return 1;
    }

    if (imdtls_verify_callback(1, client->sslClient) == 0) {
        LogMsg(0, RS_RET_NO_ERRCODE, LOG_WARNING, "imdtls: Cert Verify FAILED for DTLS client idx (%d)", idx);
        DTLScleanupSession(inst, idx);
        return 0;
    }
    client->peerVerified = 1;
    client->verifiedRenegotiations = renegotiations;
    DBGPRINTF("imdtls: Cert Verify SUCCESS for DTLS client idx (%d)\n", idx);
    return 1;
}

static void DTLSAcceptSession(instanceConf_t *inst, int idx) {
    int ret, err;
    SSL *ssl = inst->dtlsClients[idx]->sslClient;
    DBGPRINTF("imdtls: DTLSAcceptSession for Client idx (%d).\n", idx);

    // Check if the handshake has already been completed
    ret = SSL_get_state(ssl);
    if (ret != TLS_ST_OK) {
        // Existing client Finish handshake
        ERR_clear_error();
        ret = SSL_accept(ssl);
        if (ret <= 0) {
            err = SSL_get_error(ssl, ret);
            if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE) {
                inst->dtlsClients[idx]->pollEvents = (err == SSL_ERROR_WANT_WRITE) ? POLLIN | POLLOUT : POLLIN;
                DBGPRINTF("imdtls: SSL_accept didn't complete (%d). Will retry.\n", err);
            } else if (err == SSL_ERROR_SYSCALL) {
                DBGPRINTF("imdtls: SSL_accept failed SSL_ERROR_SYSCALL idx (%d), removing client.\n", idx);
                net_ossl.osslLastOpenSSLErrorMsg(NULL, err, ssl, LOG_WARNING, "DTLSHandleSessions", "SSL_accept");
                DTLScleanupSession(inst, idx);
            } else {
                // An actual error occurred
                DBGPRINTF("imdtls: SSL_accept failed (%d) idx (%d), removing client.\n", err, idx);
                net_ossl.osslLastOpenSSLErrorMsg(NULL, err, ssl, LOG_ERR, "DTLSHandleSessions", "SSL_accept");
                DTLScleanupSession(inst, idx);
            }
        } else {
            DBGPRINTF("imdtls: SSL_accept success idx (%d), adding client.\n", idx);
            inst->dtlsClients[idx]->lastActivityTime = time(NULL);
            inst->dtlsClients[idx]->pollEvents = POLLIN;
            DTLSVerifySession(inst, idx);
        }
    } else {
        DBGPRINTF("imdtls: SSL_get_state for DTLS client idx (%d) is %d\n", idx, ret);
        DTLSVerifySession(inst, idx);
    }
}

static void DTLSTerminateClients(instanceConf_t *inst) {
    // Process pending Client Data first!
    for (int i = 0; i < MAX_DTLS_CLIENTS; ++i) {
        if (inst->dtlsClients[i]->sslClient != NULL) {
            DTLScleanupSession(inst, i);
        }
    }
}

static void DTLSReadClient(instanceConf_t *inst, int idx, short revents) {
    int err;
    SSL *ssl = inst->dtlsClients[idx]->sslClient;
    DBGPRINTF("imdtls: DEBUG Check Client activity on index %d.\n", idx);
    if (revents & (POLLERR | POLLHUP | POLLNVAL)) {
        /* A queued socket error stays pending and makes poll() return
         * immediately again. Reap the session instead of repolling it. */
        DBGPRINTF("imdtls: socket error events 0x%x on index %d, removing client.\n", (unsigned)revents, idx);
        DTLScleanupSession(inst, idx);
        return;
    }
    if (revents & (POLLIN | POLLOUT)) {
        if (ssl == NULL) {
            DBGPRINTF("imdtls: DTLSHandleSessions MISSING SSL OBJ for index %d.\n", idx);
            return;
        }
        if (!SSL_is_init_finished(ssl)) {
            DTLSAcceptSession(inst, idx);
            ssl = inst->dtlsClients[idx]->sslClient;
            if (ssl == NULL || !SSL_is_init_finished(ssl)) {
                return;
            }
        }
        if (!DTLSVerifySession(inst, idx) || !(revents & inst->dtlsClients[idx]->pollEvents)) {
            return;
        }
        DBGPRINTF("imdtls: Read Client activity on index %d.\n", idx);
        char buf[MAX_DTLS_MSGSIZE];
        int len = 0;
        int reads = 0;
        inst->dtlsClients[idx]->drainPending = 0;
        do {
            ERR_clear_error();
            len = SSL_read(ssl, buf, sizeof(buf) - 1);
            if (len > 0) {
                inst->dtlsClients[idx]->pollEvents = POLLIN;
                if (!DTLSVerifySession(inst, idx)) {
                    return;
                }
                buf[len] = '\0';
                processMsg(inst, inst->dtlsClients[idx], buf, len);
            } else {
                err = SSL_get_error(ssl, len);
                if (err == SSL_ERROR_WANT_READ) {
                    inst->dtlsClients[idx]->pollEvents = POLLIN;
                    DBGPRINTF("imdtls: SSL_ERROR_WANT_READ flush rbio on index %d.\n", idx);
                    BIO *rbio = SSL_get_rbio(ssl);
                    BIO_flush(rbio);
                } else if (err == SSL_ERROR_WANT_WRITE) {
                    inst->dtlsClients[idx]->pollEvents = POLLIN | POLLOUT;
                    DBGPRINTF("imdtls: SSL_ERROR_WANT_WRITE flush wbio on index %d.\n", idx);
                    BIO *wbio = SSL_get_wbio(ssl);
                    BIO_flush(wbio);
                } else if (err == SSL_ERROR_ZERO_RETURN) {
                    /* The peer sent close_notify, so the session is over.
                     * Release it now: otherwise a datagram that arrives
                     * later keeps the socket readable, poll() returns at
                     * once and SSL_read() keeps returning ZERO_RETURN until
                     * the session timeout, using a full CPU core. */
                    DBGPRINTF("imdtls: SSL_ERROR_ZERO_RETURN on index %d, session closed by peer.\n", idx);
                    DTLScleanupSession(inst, idx);
                    break;
                } else if (err == SSL_ERROR_SYSCALL) {
                    DBGPRINTF("imdtls: SSL_ERROR_SYSCALL on index %d ERRNO %d\n", idx, errno);
                    net_ossl.osslLastOpenSSLErrorMsg(NULL, err, ssl, LOG_ERR, "DTLSReadClient", "SSL_read");
                    DTLScleanupSession(inst, idx);
                    break;
                } else {
                    DBGPRINTF("imdtls: SSL_read error %d (%d) on idx %d, rem client.\n", err, errno, idx);
                    DTLScleanupSession(inst, idx);
                    // Exit the loop if any error occurs
                    break;
                }
            }
            ++reads;
        } while (len > 0 && reads < 32);
        /* OpenSSL can retain complete DTLS records after the datagram socket
         * has been drained. Retry once on the next loop after the limit,
         * even if poll reports no new socket data. A WANT_READ clears this
         * flag, so an incomplete record cannot spin the event loop. */
        if (len > 0 && reads == 32) {
            inst->dtlsClients[idx]->drainPending = 1;
        }
    }
}

/* Compare two peer addresses (address family, address and port). */
static int DTLSSamePeer(const BIO_ADDR *a, const BIO_ADDR *b) {
    unsigned char rawA[sizeof(struct in6_addr)], rawB[sizeof(struct in6_addr)];
    size_t lenA = 0, lenB = 0;
    const int family = BIO_ADDR_family(a);

    if ((family != AF_INET && family != AF_INET6) || family != BIO_ADDR_family(b) ||
        BIO_ADDR_rawport(a) != BIO_ADDR_rawport(b)) {
        return 0;
    }
    if (!BIO_ADDR_rawaddress(a, rawA, &lenA) || !BIO_ADDR_rawaddress(b, rawB, &lenB)) {
        return 0;
    }
    return lenA == lenB && memcmp(rawA, rawB, lenA) == 0;
}

/* Returns 1 if a session for this peer exists whose handshake has not yet
 * finished. A cookie-bearing ClientHello from such a peer is a retransmission
 * that reached the listen socket before the session socket was connected.
 */
static int DTLSHandshakePendingForPeer(instanceConf_t *inst, const BIO_ADDR *client_addr) {
    BIO_ADDR *peer = BIO_ADDR_new();
    int found = 0;

    if (peer == NULL) {
        return 0;
    }
    for (int i = 0; i < MAX_DTLS_CLIENTS && !found; ++i) {
        SSL *ssl = inst->dtlsClients[i]->sslClient;
        if (ssl != NULL && !SSL_is_init_finished(ssl) && BIO_dgram_get_peer(SSL_get_rbio(ssl), peer) &&
            DTLSSamePeer(peer, client_addr)) {
            found = 1;
        }
    }
    BIO_ADDR_free(peer);
    return found;
}

/* Drop datagrams from this peer that are queued at the head of the listen
 * socket. This is called after the session socket has been connected and
 * before the server answers the ClientHello. From then on the kernel delivers
 * the peer's datagrams to the session socket, so what is still queued here
 * was sent before the server answered and can only be a retransmission of the
 * ClientHello that DTLSv1_listen() has just accepted.
 */
static void DTLSDropQueuedFromPeer(instanceConf_t *inst, const BIO_ADDR *client_addr) {
    unsigned char raw[sizeof(struct in6_addr)];
    size_t lenRaw = 0;

    if (BIO_ADDR_family(client_addr) != AF_INET || !BIO_ADDR_rawaddress(client_addr, raw, &lenRaw) ||
        lenRaw != sizeof(struct in_addr)) {
        return;
    }
    for (int i = 0; i < MAX_DTLS_CLIENTS; ++i) {
        struct sockaddr_in from;
        socklen_t lenFrom = sizeof(from);
        char probe;

        memset(&from, 0, sizeof(from));
        if (recvfrom(inst->sockfd, &probe, sizeof(probe), MSG_PEEK | MSG_DONTWAIT, (struct sockaddr *)&from, &lenFrom) <
            0) {
            break;
        }
        if (from.sin_family != AF_INET || from.sin_port != BIO_ADDR_rawport(client_addr) ||
            memcmp(&from.sin_addr, raw, sizeof(struct in_addr)) != 0) {
            break;
        }
        if (recv(inst->sockfd, &probe, sizeof(probe), MSG_DONTWAIT) < 0) {
            break;
        }
        DBGPRINTF("imdtls: dropped retransmitted ClientHello queued on the listen socket\n");
    }
}

static void DTLSHandleSessions(instanceConf_t *inst) {
    int clientIdxByPollSlot[MAX_DTLS_CLIENTS + 1];
    struct pollfd fds[MAX_DTLS_CLIENTS + 1];
    int optval = 1;
    int fdcount = 0;
    int ret, err;
    int pollTimeout = -1;
    time_t now = time(NULL);
    memset(clientIdxByPollSlot, -1, sizeof(clientIdxByPollSlot));
    memset(fds, 0, sizeof(fds));
    fds[0].fd = inst->sockfd;
    fds[0].events = POLLIN;
    DBGPRINTF("imdtls: DTLSHandleSessions ENTER \n");

    // Create FDS Array for Polling sockets
    for (int i = 0; i < MAX_DTLS_CLIENTS; ++i) {
        if (inst->dtlsClients[i]->sslClient != NULL) {
            int clientfd = -1;
            BIO_get_fd(SSL_get_wbio(inst->dtlsClients[i]->sslClient), &clientfd);
            if (clientfd < 0) {
                DBGPRINTF("imdtls: skip client idx %d with invalid fd %d\n", i, clientfd);
                continue;
            }
            fdcount++;
            DBGPRINTF("imdtls: DTLSHandleSessions handle client %d (%d)\n", fdcount, clientfd);
            fds[fdcount].fd = clientfd;
            fds[fdcount].events = inst->dtlsClients[i]->pollEvents;
            clientIdxByPollSlot[fdcount] = i;
            if (inst->dtlsClients[i]->drainPending) {
                pollTimeout = 0;
            }

            /* A nonblocking DTLS handshake needs its retransmission timer
             * serviced even if no socket becomes ready. */
            if (!SSL_is_init_finished(inst->dtlsClients[i]->sslClient)) {
                struct timeval tv;
                if (DTLSv1_get_timeout(inst->dtlsClients[i]->sslClient, &tv)) {
                    long long ms = (long long)tv.tv_sec * 1000 + (tv.tv_usec + 999) / 1000;
                    int delay = ms > INT_MAX ? INT_MAX : (int)ms;
                    if (pollTimeout < 0 || delay < pollTimeout) {
                        pollTimeout = delay;
                    }
                }
            }
            long long idleSeconds =
                (long long)inst->timeout - (long long)difftime(now, inst->dtlsClients[i]->lastActivityTime);
            long long idleMs = idleSeconds <= 0 ? 0 : idleSeconds * 1000;
            int idleDelay = idleMs > INT_MAX ? INT_MAX : (int)idleMs;
            if (pollTimeout < 0 || idleDelay < pollTimeout) {
                pollTimeout = idleDelay;
            }
        }
    }

    DBGPRINTF("imdtls: Waiting for poll (clients %d) ...\n", fdcount);
    ret = poll(fds, fdcount + 1, pollTimeout);
    if (glbl.GetGlobalInputTermState() == 1) {
        DBGPRINTF("imdtls: DTLSHandleSessions Terminate State\n");
        return; /* terminate input! */
    }
    if (ret < 0) {
        DBGPRINTF("imdtls: DTLSHandleSessions ERROR poll failed %d with err %d\n", ret, errno);
        return;
    }

    // Process pending Client Data first!
    DBGPRINTF("imdtls: DTLSHandleSessions handle client sockets (%d) \n", fdcount);
    for (int i = 1; i <= fdcount; ++i) {
        if (clientIdxByPollSlot[i] >= 0) {
            int idx = clientIdxByPollSlot[i];
            short revents = fds[i].revents | (inst->dtlsClients[idx]->drainPending ? POLLIN : 0);
            DTLSReadClient(inst, idx, revents);
        }
    }

    // Check session timeouts
    for (int i = 0; i < MAX_DTLS_CLIENTS; ++i) {
        if (inst->dtlsClients[i]->sslClient != NULL) {
            if (!SSL_is_init_finished(inst->dtlsClients[i]->sslClient)) {
                struct timeval tv;
                if (DTLSv1_get_timeout(inst->dtlsClients[i]->sslClient, &tv) && tv.tv_sec == 0 && tv.tv_usec == 0 &&
                    DTLSv1_handle_timeout(inst->dtlsClients[i]->sslClient) < 0) {
                    DBGPRINTF("imdtls: DTLS retransmission failed for client index %d.\n", i);
                    DTLScleanupSession(inst, i);
                    continue;
                }
            }
            if (difftime(time(NULL), inst->dtlsClients[i]->lastActivityTime) >= inst->timeout) {
                DBGPRINTF("imdtls: Session timeout (%d) for client index %d.\n", i, inst->timeout);
                DTLScleanupSession(inst, i);
                continue;
            }
        }
    }

    // Check MAIN socket for new connections
    if (fds[0].revents & POLLIN) {
        DBGPRINTF("imdtls: DTLSHandleSessions handle main socket\n");

        // Create BIO Object for potential new client
        BIO *sbio = BIO_new_dgram(inst->sockfd, BIO_NOCLOSE);
        if (sbio == NULL) {
            LogError(0, NO_ERRCODE, "imdtls: unable to allocate DTLS listener BIO");
            return;
        }
        BIO_ctrl(sbio, BIO_CTRL_DGRAM_MTU_DISCOVER, 0, NULL);

        // Create SSL Object for new client and apply default callbacks
        SSL *ssl = SSL_new(inst->pNetOssl->ctx);
        if (ssl == NULL) {
            LogError(0, NO_ERRCODE, "imdtls: unable to allocate DTLS SSL object");
            BIO_free(sbio);
            return;
        }
        SSL_set_bio(ssl, sbio, sbio);
        SSL_set_accept_state(ssl);
        if (inst->pNetOssl->authMode != OSSL_AUTH_CERTANON) {
            dbgprintf("imdtls: enable certificate checking (Mode=%d, VerifyDepth=%d)\n", inst->pNetOssl->authMode,
                      inst->CertVerifyDepth);
            net_ossl.osslSetSslVerifyCallback(ssl, SSL_VERIFY_PEER | SSL_VERIFY_FAIL_IF_NO_PEER_CERT);
            if (inst->CertVerifyDepth != 0) {
                SSL_set_verify_depth(ssl, inst->CertVerifyDepth);
            }
        }

        // Store reference in SSL obj
        SSL_set_ex_data(ssl, 0, NULL); /* Reserved for pTcp */
        SSL_set_ex_data(ssl, 1, NULL); /* Reserved for permitExpiredCerts */
        SSL_set_ex_data(ssl, 2, inst); /* Used in imdtls */

        // Debug Callback for conn sbio!
        net_ossl.osslSetBioCallback(sbio);

        // Connect the new Client
        BIO_ADDR *client_addr = BIO_ADDR_new();
        if (client_addr == NULL) {
            LogError(0, NO_ERRCODE, "imdtls: unable to allocate DTLS client address helper");
            SSL_free(ssl);
            return;
        }

        // Start DTLS Listen and Session
        do {
            /* Clear stale queue entries so a non-empty queue after the call
             * reliably indicates a failure of this call.  Also reset errno so
             * the post-call errno check is meaningful. */
            ERR_clear_error();
            errno = 0;
            ret = DTLSv1_listen(ssl, client_addr);
            if (ret > 0) {
                dbgprintf("imdtls: DTLSHandleSessions DTLSv1_listen SUCCESS\n");
                if (DTLSHandshakePendingForPeer(inst, client_addr)) {
                    /* A second session for the same peer would share the
                     * address pair of the first one and both handshakes
                     * would stall until the session timeout. */
                    DBGPRINTF("imdtls: ignoring retransmitted ClientHello, handshake already in progress\n");
                    SSL_free(ssl);
                    break;
                }
                // Create new CLIENT socket for communication!
                int clientfd = socket(BIO_ADDR_family(client_addr), SOCK_DGRAM, 0);
                if (clientfd < 0) {
                    LogError(0, NO_ERRCODE,
                             "imdtls: DTLSHandleSessions unable to create"
                             " client socket");
                    SSL_free(ssl);
                    break;
                }
                setsockopt(clientfd, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval));
                setsockopt(clientfd, SOL_SOCKET, SO_REUSEPORT, &optval, sizeof(optval));
                // Bind and Connect Client Socket
                if (bind(clientfd, (struct sockaddr *)&inst->server_addr, sizeof(struct sockaddr_in)) < 0) {
                    LogError(0, NO_ERRCODE,
                             "imdtls: DTLSHandleSessions unable to bind"
                             " client socket"
                             " ignoring port %d bind-address %s.",
                             inst->port, inst->pszBindAddr);
                    close(clientfd);
                    SSL_free(ssl);
                    break;
                }
                // Set new fd and set BIO to connected
                BIO *rbio = SSL_get_rbio(ssl);
                BIO_set_fd(rbio, clientfd, BIO_NOCLOSE);

                // Set and activate timeouts
                struct timeval timeout;
                timeout.tv_sec = inst->timeout;
                timeout.tv_usec = 0;
                BIO_ctrl(rbio, BIO_CTRL_DGRAM_SET_RECV_TIMEOUT, 0, &timeout);

                // Set BIO to connected
                ERR_clear_error();
                ret = BIO_connect(clientfd, client_addr, 0);
                if (ret == 0) {
                    err = SSL_get_error(ssl, ret);
                    DBGPRINTF("imdtls: DTLSHandleSessions BIO_connect ERROR %d\n", err);
                    net_ossl.osslLastOpenSSLErrorMsg(NULL, err, ssl, LOG_WARNING, "DTLSHandleSessions", "BIO_connect");
                    LogMsg(0, RS_RET_NO_ERRCODE, LOG_WARNING, "imdtls: BIO_connect failed for DTLS client");
                    close(clientfd);
                    SSL_free(ssl);
                } else {
                    int addedClient = 0;
                    BIO_ctrl_set_connected(rbio, client_addr);
                    DBGPRINTF("imdtls: BIO_connect succeeded.\n");
                    /* BIO_connect can reset the socket's blocking mode. Set
                     * O_NONBLOCK only after the BIO has been connected. */
                    int flags = fcntl(clientfd, F_GETFL, 0);
                    if (flags < 0 || fcntl(clientfd, F_SETFL, flags | O_NONBLOCK) < 0) {
                        LogError(0, NO_ERRCODE, "imdtls: unable to make client socket non-blocking");
                        close(clientfd);
                        SSL_free(ssl);
                        break;
                    }

                    DTLSDropQueuedFromPeer(inst, client_addr);

                    // Add to DTLS Clients
                    for (int i = 0; i < MAX_DTLS_CLIENTS; ++i) {
                        if (inst->dtlsClients[i]->sslClient == NULL) {
                            inst->dtlsClients[i]->sslClient = ssl;
                            inst->dtlsClients[i]->lastActivityTime = time(NULL);
                            inst->dtlsClients[i]->peerVerified = 0;
                            inst->dtlsClients[i]->verifiedRenegotiations = 0;
                            inst->dtlsClients[i]->pollEvents = POLLIN;
                            inst->dtlsClients[i]->drainPending = 0;
                            DBGPRINTF("imdtls: New Client added at idx %d.\n", i);
                            DTLSAcceptSession(inst, i);
                            addedClient = 1;
                            break;
                        }
                    }
                    if (!addedClient) {
                        LogMsg(0, RS_RET_NO_ERRCODE, LOG_WARNING,
                               "imdtls: maximum number of DTLS clients reached, dropping new client");
                        close(clientfd);
                        SSL_free(ssl);
                    }
                }
                break;
            } else {
                err = SSL_get_error(ssl, ret);
                /* Retry on EAGAIN (recv timeout, no datagram) and on ret == 0
                 * with an empty error queue (no usable handshake data yet). */
                if (err == SSL_ERROR_SYSCALL && (errno == EAGAIN || (ret == 0 && ERR_peek_error() == 0))) {
                    DBGPRINTF("imdtls: DTLSv1_listen RET %d (ERR %d / ERRNO %d), defer\n", ret, err, errno);
                    /* DTLSv1_listen is stateless across the cookie exchange.
                     * Return to poll instead of waiting here for a second flight. */
                    SSL_free(ssl);
                    break;
                } else {
                    DBGPRINTF("imdtls: DTLSv1_listen RET %d (ERR %d / ERRNO %d), abort\n", ret, err, errno);
                    net_ossl.osslLastOpenSSLErrorMsg(NULL, err, ssl, LOG_WARNING, "DTLSHandleSessions",
                                                     "DTLSv1_listen");
                    LogMsg(0, RS_RET_NO_ERRCODE, LOG_WARNING, "imdtls: DTLSv1_listen failed for DTLS client");
                    SSL_free(ssl);
                    break;
                }
            }
        } while (1);
        BIO_ADDR_free(client_addr);
    }
}

static void *startDtlsHandler(void *myself) {
    instanceConf_t *inst = (instanceConf_t *)myself;
    DBGPRINTF("imdtls: start DtlsHandler for thread %s\n", inst->pszInputName);

    /* DTLS Receiving Loop */
    while (glbl.GetGlobalInputTermState() == 0) {
        DBGPRINTF("imdtls: begin handle DTSL Client Sessions\n");
        DTLSHandleSessions(inst);
    }

    /* DTLS Terminate Sessions */
    DBGPRINTF("imdtls: Terminate DTLS Client Sessions\n");
    DTLSTerminateClients(inst);

    DBGPRINTF("imdtls: stop DtlsHandler for thread %s\n", inst->pszInputName);
    return NULL;
}

/* Set permitted peers. It is depending on the auth mode if this are
 * fingerprints or names. -- rgerhards, 2008-05-19
 */
static rsRetVal SetPermPeers(instanceConf_t *inst, permittedPeers_t *pPermPeers) {
    DEFiRet;
    if (pPermPeers == NULL) FINALIZE;

    if (inst->pNetOssl->authMode != OSSL_AUTH_CERTFINGERPRINT && inst->pNetOssl->authMode != OSSL_AUTH_CERTNAME) {
        LogError(0, RS_RET_VALUE_NOT_IN_THIS_MODE,
                 "authentication not supported by imdtls in the configured authentication mode");
        ABORT_FINALIZE(RS_RET_VALUE_NOT_IN_THIS_MODE);
    }
    inst->pNetOssl->pPermPeers = pPermPeers;
finalize_it:
    RETiRet;
}
BEGINnewInpInst
    struct cnfparamvals *pvals;
    instanceConf_t *inst = NULL;
    int i, j;
    FILE *fp;
    CODESTARTnewInpInst;
    DBGPRINTF("newInpInst (imdtls)\n");

    if ((pvals = nvlstGetParams(lst, &inppblk, NULL)) == NULL) {
        ABORT_FINALIZE(RS_RET_MISSING_CNFPARAMS);
    }

    if (Debug) {
        dbgprintf("input param blk in imdtls:\n");
        cnfparamsPrint(&inppblk, pvals);
    }

    CHKiRet(createInstance(&inst));

    for (i = 0; i < inppblk.nParams; ++i) {
        if (!pvals[i].bUsed) continue;
        if (!strcmp(inppblk.descr[i].name, "port")) {
            CHKmalloc(inst->pszBindPort = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(inppblk.descr[i].name, "address")) {
            CHKmalloc(inst->pszBindAddr = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(inppblk.descr[i].name, "listenportfilename")) {
            CHKmalloc(inst->pszLstnPortFileName = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(inppblk.descr[i].name, "timeout")) {
            inst->timeout = (int)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "ruleset")) {
            CHKmalloc(inst->pszBindRuleset = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(inppblk.descr[i].name, "name")) {
            CHKmalloc(inst->pszInputName = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(inppblk.descr[i].name, "tls.authmode")) {
            char *pszAuthMode;
            CHKmalloc(pszAuthMode = es_str2cstr(pvals[i].val.d.estr, NULL));
            const rsRetVal auth_ret = dtls_parse_auth_mode("imdtls", pszAuthMode, &inst->pNetOssl->authMode);
            free(pszAuthMode);
            CHKiRet(auth_ret);
        } else if (!strcmp(inppblk.descr[i].name, "tls.cacert")) {
            CHKmalloc(inst->pNetOssl->pszCAFile = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
            fp = fopen((const char *)inst->pNetOssl->pszCAFile, "r");
            if (fp == NULL) {
                LogError(errno, RS_RET_NO_FILE_ACCESS, "error: certificate file %s couldn't be accessed",
                         inst->pNetOssl->pszCAFile);
            } else {
                fclose(fp);
            }
        } else if (!strcmp(inppblk.descr[i].name, "tls.mycert")) {
            CHKmalloc(inst->pNetOssl->pszCertFile = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
            fp = fopen((const char *)inst->pNetOssl->pszCertFile, "r");
            if (fp == NULL) {
                LogError(errno, RS_RET_NO_FILE_ACCESS, "error: certificate file %s couldn't be accessed",
                         inst->pNetOssl->pszCertFile);
            } else {
                fclose(fp);
            }
        } else if (!strcmp(inppblk.descr[i].name, "tls.myprivkey")) {
            CHKmalloc(inst->pNetOssl->pszKeyFile = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
            fp = fopen((const char *)inst->pNetOssl->pszKeyFile, "r");
            if (fp == NULL) {
                LogError(errno, RS_RET_NO_FILE_ACCESS, "error: certificate file %s couldn't be accessed",
                         inst->pNetOssl->pszKeyFile);
            } else {
                fclose(fp);
            }
        } else if (!strcmp(inppblk.descr[i].name, "tls.tlscfgcmd")) {
            CHKmalloc(inst->tlscfgcmd = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(inppblk.descr[i].name, "tls.permittedpeer")) {
            for (j = 0; j < pvals[i].val.d.ar->nmemb; ++j) {
                uchar *const peer = (uchar *)es_str2cstr(pvals[i].val.d.ar->arr[j], NULL);
                CHKmalloc(peer);
                iRet = net.AddPermittedPeer(&inst->pPermPeersRoot, peer);
                free(peer);
                CHKiRet(iRet);
            }
        } else {
            dbgprintf(
                "imdtls: program error, non-handled "
                "param '%s'\n",
                inppblk.descr[i].name);
        }
    }

    /* check if no port is set. If not, we use DEFAULT of 4433 */
    if (inst->pszBindPort == NULL) {
        CHKmalloc(inst->pszBindPort = (uchar *)strdup("4433"));
    }
    inst->port = atoi((char *)inst->pszBindPort);
    /* check if BinAddr is set. If not, we use DEFAULT of 0.0.0.0 */
    if (inst->pszBindAddr == NULL) {
        CHKmalloc(inst->pszBindAddr = (uchar *)strdup("0.0.0.0"));
    }

    // Assign Loaded Peers to Netossl
    inst->permitted_peers_result = SetPermPeers(inst, inst->pPermPeersRoot);

    /* all ok, ready to start up */
    inst->bEnableLstn = -1;

finalize_it:
    CODE_STD_FINALIZERnewInpInst cnfparamvalsDestruct(pvals, &inppblk);
ENDnewInpInst


BEGINbeginCnfLoad
    CODESTARTbeginCnfLoad;
    loadModConf = pModConf;
    pModConf->pConf = pConf;
    pModConf->pszBindRuleset = NULL;
    pModConf->drvrAuthMode = OSSL_AUTH_CERTANON;
    /* init legacy config variables */
    cs.pszBindRuleset = NULL;
ENDbeginCnfLoad


BEGINsetModCnf
    struct cnfparamvals *pvals = NULL;
    int i;
    CODESTARTsetModCnf;
    pvals = nvlstGetParams(lst, &modpblk, NULL);
    if (pvals == NULL) {
        LogError(0, RS_RET_MISSING_CNFPARAMS,
                 "imdtls: error processing module "
                 "config parameters [module(...)]");
        ABORT_FINALIZE(RS_RET_MISSING_CNFPARAMS);
    }

    if (Debug) {
        dbgprintf("module (global) param blk for imdtls:\n");
        cnfparamsPrint(&modpblk, pvals);
    }

    for (i = 0; i < modpblk.nParams; ++i) {
        if (!pvals[i].bUsed) continue;
        if (!strcmp(modpblk.descr[i].name, "tls.authmode")) {
            char *pszAuthMode;
            CHKmalloc(pszAuthMode = es_str2cstr(pvals[i].val.d.estr, NULL));
            const rsRetVal auth_ret = dtls_parse_auth_mode("imdtls", pszAuthMode, &loadModConf->drvrAuthMode);
            free(pszAuthMode);
            CHKiRet(auth_ret);
        } else if (!strcmp(modpblk.descr[i].name, "ruleset")) {
            loadModConf->pszBindRuleset = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL);
        } else {
            dbgprintf(
                "imdtls: program error, non-handled "
                "param '%s' in beginCnfLoad\n",
                modpblk.descr[i].name);
        }
    }
finalize_it:
    if (pvals != NULL) cnfparamvalsDestruct(pvals, &modpblk);
ENDsetModCnf


BEGINendCnfLoad
    CODESTARTendCnfLoad;
    if (loadModConf->pszBindRuleset == NULL) {
        if ((cs.pszBindRuleset == NULL) || (cs.pszBindRuleset[0] == '\0')) {
            loadModConf->pszBindRuleset = NULL;
        } else {
            CHKmalloc(loadModConf->pszBindRuleset = ustrdup(cs.pszBindRuleset));
        }
    } else {
        if ((cs.pszBindRuleset != NULL) && (cs.pszBindRuleset[0] != '\0')) {
            LogError(0, RS_RET_DUP_PARAM,
                     "imdtls: ruleset "
                     "set via legacy directive ignored");
        }
    }
finalize_it:
    free(cs.pszBindRuleset);
    cs.pszBindRuleset = NULL;
    loadModConf = NULL; /* done loading */
ENDendCnfLoad


BEGINcheckCnf
    instanceConf_t *inst;
    CODESTARTcheckCnf;
    for (inst = pModConf->root; inst != NULL; inst = inst->next) {
        if (pModConf->pConf->globals.bRequireAllInputs && inst->permitted_peers_result != RS_RET_OK) {
            LogError(
                0, inst->permitted_peers_result,
                "imdtls: tls.permittedpeer is not supported by the configured authentication mode; input rejected");
            ABORT_FINALIZE(inst->permitted_peers_result);
        }
        if (inst->pszBindRuleset == NULL && pModConf->pszBindRuleset != NULL) {
            CHKmalloc(inst->pszBindRuleset = ustrdup(pModConf->pszBindRuleset));
        }
        std_checkRuleset(pModConf, inst);
    }
finalize_it:
ENDcheckCnf


BEGINactivateCnfPrePrivDrop
    instanceConf_t *inst;
    CODESTARTactivateCnfPrePrivDrop;
    runModConf = pModConf;
    DBGPRINTF("imdtls: activate addListners for dtls\n");
    for (inst = runModConf->root; inst != NULL; inst = inst->next) {
        const rsRetVal local_ret = addListner(pModConf, inst);
        if (runConf->globals.bRequireAllInputs && local_ret != RS_RET_OK) ABORT_FINALIZE(local_ret);
    }
finalize_it:
    if (iRet != RS_RET_OK && runConf->globals.bRequireAllInputs) {
        for (inst = runModConf->root; inst != NULL; inst = inst->next) {
            if (inst->port_file_written) {
                unlink((const char *)inst->pszLstnPortFileName);
                inst->port_file_written = 0;
            }
            DTLSCloseSocket(inst);
        }
    }
ENDactivateCnfPrePrivDrop

BEGINactivateCnf
    CODESTARTactivateCnf;
ENDactivateCnf


BEGINfreeCnf
    instanceConf_t *inst, *del;
    int i;
    CODESTARTfreeCnf;
    for (inst = pModConf->root; inst != NULL;) {
        free(inst->pszBindPort);
        if (inst->pszBindAddr != NULL) {
            free(inst->pszBindAddr);
        }
        free(inst->pszLstnPortFileName);
        free(inst->pszBindRuleset);
        free(inst->pszInputName);

        // --- CleanUP OpenSSL ressources
        // Remove SSL CLients
        if (inst->dtlsClients != NULL) {
            for (i = 0; i < MAX_DTLS_CLIENTS; ++i) {
                DTLScleanupSession(inst, i);
                free(inst->dtlsClients[i]);
            }
            free(inst->dtlsClients);
        }

        // DeConstruct pNetOssl helper
        net_ossl.Destruct(&inst->pNetOssl);

        // ---

        if (inst->pPermPeersRoot != NULL) {
            net.DestructPermittedPeers(&inst->pPermPeersRoot);
        }

        if (inst->bEnableLstn) {
            prop.Destruct(&inst->pInputName);
            statsobj.Destruct(&(inst->stats));
        }
        del = inst;
        inst = inst->next;
        free(del);
    }
    free(pModConf->pszBindRuleset);
ENDfreeCnf


/* This function is called to gather input.
 * In essence, it just starts the pool of workers. To save resources,
 * we run one of the workers on our own thread -- otherwise that thread would
 * just idle around and wait for the workers to finish.
 */
BEGINrunInput
    instanceConf_t *inst;
    pthread_attr_t wrkrThrdAttr;
    CODESTARTrunInput;
    pthread_attr_init(&wrkrThrdAttr);
    pthread_attr_setstacksize(&wrkrThrdAttr, 4096 * 1024);

    DBGPRINTF("imdtls: create dtls handling threads\n");
    for (inst = runModConf->root; inst != NULL; inst = inst->next) {
        if (inst->bEnableLstn) {
            const int err = pthread_create(&inst->tid, &wrkrThrdAttr, startDtlsHandler, inst);
            if (err == 0) {
                inst->workerStarted = 1;
            } else {
                LogError(err, RS_RET_SYS_ERR, "imdtls: failed to start listener thread on port %d", inst->port);
                thrd_report_fatal_input_failure();
            }
        }
    }
    pthread_attr_destroy(&wrkrThrdAttr);

    DBGPRINTF("imdtls: starting to wait for close condition\n");
    while (glbl.GetGlobalInputTermState() == 0) {
        srSleep(0, 400000);
    }

    DBGPRINTF("imdtls: received close signal, signaling instance threads...\n");
    for (inst = runModConf->root; inst != NULL; inst = inst->next) {
        if (inst->workerStarted) {
            pthread_kill(inst->tid, SIGTTIN);
            if (inst->sockfd >= 0) {
                shutdown(inst->sockfd, SHUT_RDWR);
            }
        }
    }

    DBGPRINTF("imdtls: threads signaled, waiting for join...");
    for (inst = runModConf->root; inst != NULL; inst = inst->next) {
        if (inst->workerStarted) {
            pthread_join(inst->tid, NULL);
            inst->workerStarted = 0;
        }
        DTLSCloseSocket(inst);
    }

    DBGPRINTF("imdtls: finished threads, stopping\n");
ENDrunInput


BEGINwillRun
    CODESTARTwillRun;
    /* we need to create the inputName property (only once during our lifetime) */
    CHKiRet(prop.Construct(&pInputName));
    CHKiRet(prop.SetString(pInputName, UCHAR_CONSTANT("imdtls"), sizeof("imdtls") - 1));
    CHKiRet(prop.ConstructFinalize(pInputName));
finalize_it:
ENDwillRun

/* This function is called by the framework after runInput() has been terminated. It
 * shall free any resources and prepare the module for unload.
 * CODEqueryEtryPt_STD_IMOD_QUERIES
 */
BEGINafterRun
    CODESTARTafterRun;
    /* TODO: do cleanup here ?! */
    dbgprintf("imdtls: AfterRun\n");
    if (pInputName != NULL) prop.Destruct(&pInputName);
ENDafterRun

BEGINmodExit
    CODESTARTmodExit;
    DBGPRINTF("imdtls: modExit\n");
    /* release objects we used */
    objRelease(net_ossl, LM_NET_OSSL_FILENAME);
    objRelease(statsobj, CORE_COMPONENT);
    objRelease(ruleset, CORE_COMPONENT);
    objRelease(datetime, CORE_COMPONENT);
    objRelease(prop, CORE_COMPONENT);
    objRelease(net, LM_NET_FILENAME);
    objRelease(glbl, CORE_COMPONENT);
ENDmodExit

BEGINisCompatibleWithFeature
    CODESTARTisCompatibleWithFeature;
    if (eFeat == sFEATURENonCancelInputTermination) iRet = RS_RET_OK;
ENDisCompatibleWithFeature

BEGINqueryEtryPt
    CODESTARTqueryEtryPt;
    CODEqueryEtryPt_STD_IMOD_QUERIES;
    CODEqueryEtryPt_STD_CONF2_QUERIES;
    CODEqueryEtryPt_STD_CONF2_setModCnf_QUERIES;
    CODEqueryEtryPt_STD_CONF2_PREPRIVDROP_QUERIES;
    CODEqueryEtryPt_STD_CONF2_IMOD_QUERIES;
    CODEqueryEtryPt_IsCompatibleWithFeature_IF_OMOD_QUERIES;
ENDqueryEtryPt

BEGINmodInit()
    CODESTARTmodInit;
    *ipIFVersProvided = CURR_MOD_IF_VERSION; /* we only support the current interface specification */
    CODEmodInit_QueryRegCFSLineHdlr DBGPRINTF("imdtls: modInit\n");
    /* request objects we use */
    CHKiRet(objUse(glbl, CORE_COMPONENT));
    CHKiRet(objUse(prop, CORE_COMPONENT));
    CHKiRet(objUse(net, LM_NET_FILENAME));
    CHKiRet(objUse(net_ossl, LM_NET_OSSL_FILENAME));
    CHKiRet(objUse(datetime, CORE_COMPONENT));
    CHKiRet(objUse(ruleset, CORE_COMPONENT));
    CHKiRet(objUse(statsobj, CORE_COMPONENT));
ENDmodInit
