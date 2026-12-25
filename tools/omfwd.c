/* SPDX-License-Identifier: Apache-2.0 */

/* omfwd.c
 * This is the implementation of the build-in forwarding output module.
 *
 * NOTE: read comments in module-template.h to understand how this file
 *	 works!
 *
 * Copyright 2007-2026 Adiscon GmbH.
 *
 * This file is part of rsyslog.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *	 http://www.apache.org/licenses/LICENSE-2.0
 *	 -or-
 *	 see COPYING.ASL20 in the source distribution
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
#include "config.h"
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <netinet/in.h>
#include <netdb.h>
#include <fnmatch.h>
#include <assert.h>
#include <errno.h>
#include <ctype.h>
#include <unistd.h>
#include <stdint.h>
#include <fcntl.h>
#include <zlib.h>
#ifdef ENABLE_LIBZSTD
    #include <zstd.h>
#endif
#include <pthread.h>
#include <arpa/inet.h>
#include <arpa/nameser.h>
#include <resolv.h>
#ifndef MAXDNAME
    #define MAXDNAME 1025
#endif
#include "rsyslog.h"
#include "syslogd.h"
#include "conf.h"
#include "syslogd-types.h"
#include "srUtils.h"
#include "net.h"
#include "netstrms.h"
#include "netstrm.h"
#include "omfwd.h"
#include "template.h"
#include "msg.h"
#include "action.h"
#include "tcpclt.h"
#include "cfsysline.h"
#include "module-template.h"
#include "glbl.h"
#include "rsconf.h"
#include "errmsg.h"
#include "unicode-helper.h"
#include "parserif.h"
#include "ratelimit.h"
#include "statsobj.h"
#include "datetime.h"

MODULE_TYPE_OUTPUT;
MODULE_TYPE_NOKEEP;
MODULE_CNFNAME("omfwd")

/* internal structures
 */
DEF_OMOD_STATIC_DATA;
DEFobjCurrIf(glbl) DEFobjCurrIf(net) DEFobjCurrIf(netstrms) DEFobjCurrIf(netstrm) DEFobjCurrIf(tcpclt)
    DEFobjCurrIf(statsobj) DEFobjCurrIf(datetime)
/* some local constants (just) for better readybility */
#define IS_FLUSH 1
#define NO_FLUSH 0

        typedef struct _targetStats {
    statsobj_t *stats;
    intctr_t sentBytes;
    intctr_t sentMsgs;
    intctr_t numConnects;
    DEF_ATOMIC_HELPER_MUT64(mut_sentBytes);
    DEF_ATOMIC_HELPER_MUT64(mut_sentMsgs);
    DEF_ATOMIC_HELPER_MUT64(mut_numConnects);
} targetStats_t;

typedef struct _instanceData {
    uchar *tplName; /* name of assigned template */
    action_t *pAction;
    uchar *pszStrmDrvr;
    uchar *pszStrmDrvrAuthMode;
    uchar *pszStrmDrvrPermitExpiredCerts;
    uchar *pszStrmDrvrRemoteSNI; /* Optional TLS SNI to use for the remote server (instead of its hostname) */
    permittedPeers_t *pPermPeers;
    int iStrmDrvrMode;
    sbool bStrmDrvrModeSet;
    int iStrmDrvrExtendedCertCheck; /* verify also purpose OID in certificate extended field */
    int iStrmDrvrSANPreference; /* ignore CN when any SAN set */
    int iStrmTlsVerifyDepth; /**< Verify Depth for certificate chains */
    const uchar *pszStrmDrvrCAFile;
    const uchar *pszStrmDrvrCRLFile;
    const uchar *pszStrmDrvrCAExtraFiles;
    const uchar *pszStrmDrvrKeyFile;
    const uchar *pszStrmDrvrCertFile;
    int nTargets;
    int nActiveTargets; /* how many targets have been active the last time? */
    DEF_ATOMIC_HELPER_MUT(mut_nActiveTargets);
    char **target_name;
    char *targetSrv;
    int nPorts;
    char **ports;
    net_source_policy_t *source_policy; /**< Immutable configured source-address selection policy */
    char *udp_source_name; /**< Legacy UDP source resolved when the worker opens sockets */
    char *device;
    int compressionLevel; /* 0 - no compression, else level for zlib */
#define COMPRESS_DRIVER_ZLIB 0
#define COMPRESS_DRIVER_ZSTD 1
    uint8_t compressionDriver;
    int protocol;
    char *network_namespace;
    int iRebindInterval; /* rebind interval */
    sbool bKeepAlive;
    int iKeepAliveIntvl;
    int iKeepAliveProbes;
    int iKeepAliveTime;
    int tcp_user_timeout_ms;
    int iConErrSkip; /* skipping excessive connection errors */
    uchar *gnutlsPriorityString;
    int ipfreebind;

#define FORW_UDP 0
#define FORW_TCP 1
    /* following fields for UDP-based delivery */
    int bSendToAll;
    int iUDPSendDelay;
    int UDPSendBuf;
    /* following fields for TCP-based delivery */
    TCPFRAMINGMODE tcp_framing;
    uchar tcp_framingDelimiter;
    int bResendLastOnRecon; /* should the last message be re-sent on a successful reconnect? */
    int bExtendedConnCheck; /* do extended connection checking? */
#define COMPRESS_NEVER 0
#define COMPRESS_SINGLE_MSG 1 /* old, single-message compression */
    /* all other settings are for stream-compression */
#define COMPRESS_STREAM_ALWAYS 2
    uint8_t compressionMode;
    sbool strmCompFlushOnTxEnd; /* flush stream compression on transaction end? */
    unsigned poolResumeInterval;
#define POOL_RR 0 /* round-robin target selection (default) */
#define POOL_HASH 1 /* deterministic hash(key) target selection */
    int pool_policy; /* POOL_RR | POOL_HASH: how a target is picked from the pool */
    uchar *pool_hash_key_tpl; /* template rendering the routing key (POOL_HASH only) */
    int num_tpls; /* # of templates requested for this action (1, or 2 with pool.hashkey) */
    int ratelimitInterval;
    int ratelimitBurst;
    uchar *pszRatelimitName;
    ratelimit_t *ratelimiter;
    targetStats_t *target_stats;
} instanceData;

/**
 * @brief Worker-owned UDP socket bound to one source-policy entry.
 * @details Nodes are created lazily during UDP delivery and cached per target
 *          until that target is destroyed or rebound.
 */
typedef struct udpSourceSocket_s {
    const net_source_entry_t *source; /**< Policy entry that selected this bound socket */
    int fd; /**< UDP socket descriptor bound to @c source */
    struct udpSourceSocket_s *next; /**< Next socket in the target's cache */
} udpSourceSocket_t;

typedef struct targetData {
    instanceData *pData;
    struct wrkrInstanceData *pWrkrData; /* forward def of struct */
    netstrms_t *pNS; /* netstream subsystem */
    netstrm_t *pNetstrm; /* our output netstream */
    char *target_name;
    char *port;
    struct addrinfo *f_addr;
    int *pSockArray; /**< UDP sockets for default or named source selection */
    sa_family_t *pSockFamilies; /**< Socket families for a named source */
    udpSourceSocket_t *udpSourceSockets; /**< Per-policy-source UDP socket cache; unused without source_policy */
    int bIsConnected; /* are we connected to remote host? 0 - no, 1 - yes, UDP means addr resolved */
    int nXmit; /* number of transmissions since last (re-)bind */
    tcpclt_t *pTCPClt; /* our tcpclt object */
    sbool bInDestruct; /* guard against recursive teardown on send failure */
    sbool bzInitDone; /* did we do an init of zstrm already? */
    z_stream zstrm; /* zip stream to use for tcp compression */
#ifdef ENABLE_LIBZSTD
    ZSTD_CCtx *zstdCctx;
#endif
    /* we know int is sufficient, as we have the fixed buffer size above! so no need for size_t */
    int maxLenSndBuf; /* max usable length of sendbuf - primarily for testing */
    int offsSndBuf; /* next free spot in send buffer */
    /* sndBuf bytes queued before the current commitTransaction; 0 once the
     * buffer was written out. pool.policy="hash" rolls back to it on a
     * deferred send, because the action engine replays the batch. */
    int offs_snd_buf_tx_start;
    /* pool.policy="hash": a write on this connection returned RS_RET_RETRY
     * and is still owed with the same bytes, so the send buffer must not
     * shrink. Cleared when the buffer is written out or the connection is
     * torn down (a new TLS session owes nothing). */
    sbool hash_write_pending;
    sbool hash_write_pending_tx; /* hash_write_pending was set by the current commitTransaction */
    /* pool.policy="hash": a frame larger than sndBuf is copied here before it
     * is written, so a retried write is offered from the same address. The
     * frame handed over can be a new allocation on every call (octet-counted
     * framing, a message without the delimiter, single-message compression). */
    uchar *oversize_buf;
    size_t oversize_buf_size;
    /* length of the write on oversize_buf that returned RS_RET_RETRY and is
     * still owed, 0 if none */
    size_t oversize_owed_len;
    /* pool.policy="hash": a deferred write on partial_buf had partial_sent
     * bytes accepted before it returned RS_RET_RETRY (a TLS driver sends
     * at most one record per call). The repeat continues after them. */
    uchar *partial_buf;
    unsigned partial_sent;
    time_t ttResume;
    targetStats_t *pTargetStats;
/* sndBuf buffer size is intensionally fixed -- see no good reason to make configurable */
#define SNDBUF_FIXED_BUFFER_SIZE (16 * 1024)
    uchar sndBuf[SNDBUF_FIXED_BUFFER_SIZE];
} targetData_t;

typedef struct wrkrInstanceData {
    instanceData *pData;
    targetData_t *target;
    int nXmit; /* number of transmissions since last (re-)bind */
    unsigned actualTarget;
    unsigned wrkrID; /* an internal monotonically increasing id for correlating worker messages */
} wrkrInstanceData_t;
static unsigned wrkrID = 0;

/* config data */
typedef struct configSettings_s {
    uchar *pszTplName; /* name of the default template to use */
    uchar *pszStrmDrvr; /* name of the stream driver to use */
    int iStrmDrvrMode; /* mode for stream driver, driver-dependent (0 mostly means plain tcp) */
    sbool bStrmDrvrModeSet; /* stream driver mode was explicitly configured */
    int bResendLastOnRecon; /* should the last message be re-sent on a successful reconnect? */
    uchar *pszStrmDrvrAuthMode; /* authentication mode to use */
    uchar *pszStrmDrvrPermitExpiredCerts; /* control how to handly expired certificates */
    uchar *pszStrmDrvrRemoteSNI; /* Optional TLS SNI to use for the remote server (instead of its hostname) */
    int iTCPRebindInterval; /* support for automatic re-binding (load balancers!). 0 - no rebind */
    int iUDPRebindInterval; /* support for automatic re-binding (load balancers!). 0 - no rebind */
    int bKeepAlive;
    int iKeepAliveIntvl;
    int iKeepAliveProbes;
    int iKeepAliveTime;
    int iConErrSkip;
    uchar *gnutlsPriorityString;
    permittedPeers_t *pPermPeers;
    rsRetVal permittedPeersResult; /* legacy construction errors survive until reset */
} configSettings_t;
static configSettings_t cs;

/* tables for interfacing with the v6 config system */
/* module-global parameters */
static struct cnfparamdescr modpdescr[] = {
    {"iobuffer.maxsize", eCmdHdlrNonNegInt, 0},       {"template", eCmdHdlrGetWord, 0},
    {"streamdriver.cafile", eCmdHdlrString, 0},       {"streamdriver.crlfile", eCmdHdlrString, 0},
    {"streamdriver.caextrafiles", eCmdHdlrString, 0}, {"streamdriver.keyfile", eCmdHdlrString, 0},
    {"streamdriver.certfile", eCmdHdlrString, 0}};
static struct cnfparamblk modpblk = {CNFPARAMBLK_VERSION, sizeof(modpdescr) / sizeof(struct cnfparamdescr), modpdescr};

/* action (instance) parameters */
static struct cnfparamdescr actpdescr[] = {
    {"target", eCmdHdlrArray, 0},
    {"targetsrv", eCmdHdlrGetWord, 0},
    {"address", eCmdHdlrArray, 0},
    {"device", eCmdHdlrGetWord, 0},
    {"port", eCmdHdlrArray, 0},
    {"protocol", eCmdHdlrGetWord, 0},
    {"networknamespace", eCmdHdlrGetWord, 0},
    {"tcp_framing", eCmdHdlrGetWord, 0},
    {"tcp_framedelimiter", eCmdHdlrInt, 0},
    {"ziplevel", eCmdHdlrInt, 0},
    {"compression.mode", eCmdHdlrGetWord, 0},
    {"compression.driver", eCmdHdlrGetWord, 0},
    {"compression.stream.flushontxend", eCmdHdlrBinary, 0},
    {"ipfreebind", eCmdHdlrInt, 0},
    {"maxerrormessages", eCmdHdlrInt, CNFPARAM_DEPRECATED},
    {"rebindinterval", eCmdHdlrInt, 0},
    {"keepalive", eCmdHdlrBinary, 0},
    {"keepalive.probes", eCmdHdlrNonNegInt, 0},
    {"keepalive.time", eCmdHdlrNonNegInt, 0},
    {"keepalive.interval", eCmdHdlrNonNegInt, 0},
    {"tcp_user_timeout", eCmdHdlrNonNegInt, 0},
    {"conerrskip", eCmdHdlrNonNegInt, 0},
    {"gnutlsprioritystring", eCmdHdlrString, 0},
    {"streamdriver", eCmdHdlrGetWord, 0},
    {"streamdriver.name", eCmdHdlrGetWord, 0}, /* alias for streamdriver */
    {"streamdrivermode", eCmdHdlrInt, 0},
    {"streamdriver.mode", eCmdHdlrInt, 0}, /* alias for streamdrivermode */
    {"streamdriverauthmode", eCmdHdlrGetWord, 0},
    {"streamdriver.authmode", eCmdHdlrGetWord, 0}, /* alias for streamdriverauthmode */
    {"streamdriverpermittedpeers", eCmdHdlrGetWord, 0},
    {"streamdriver.permitexpiredcerts", eCmdHdlrGetWord, 0},
    {"streamdriverremotesni", eCmdHdlrString, 0},
    {"streamdriver.remotesni", eCmdHdlrString, 0},
    {"streamdriver.CheckExtendedKeyPurpose", eCmdHdlrBinary, 0},
    {"streamdriver.PrioritizeSAN", eCmdHdlrBinary, 0},
    {"streamdriver.TlsVerifyDepth", eCmdHdlrPositiveInt, 0},
    {"streamdriver.cafile", eCmdHdlrString, 0},
    {"streamdriver.crlfile", eCmdHdlrString, 0},
    {"streamdriver.caextrafiles", eCmdHdlrString, 0},
    {"streamdriver.keyfile", eCmdHdlrString, 0},
    {"streamdriver.certfile", eCmdHdlrString, 0},
    {"resendlastmsgonreconnect", eCmdHdlrBinary, 0},
    {"extendedconnectioncheck", eCmdHdlrBinary, 0},
    {"udp.sendtoall", eCmdHdlrBinary, 0},
    {"udp.senddelay", eCmdHdlrInt, 0},
    {"udp.sendbuf", eCmdHdlrSize, 0},
    {"template", eCmdHdlrGetWord, 0},
    {"pool.resumeinterval", eCmdHdlrPositiveInt, 0},
    {"pool.policy", eCmdHdlrGetWord, 0},
    {"pool.hashkey", eCmdHdlrGetWord, 0},
    {"ratelimit.interval", eCmdHdlrInt, 0},
    {"ratelimit.burst", eCmdHdlrInt, 0},
    {"ratelimit.name", eCmdHdlrString, 0}};
static struct cnfparamblk actpblk = {CNFPARAMBLK_VERSION, sizeof(actpdescr) / sizeof(struct cnfparamdescr), actpdescr};

struct modConfData_s {
    rsconf_t *pConf; /* our overall config object */
    uchar *tplName; /* default template */
    uchar *pszStrmDrvrCAFile; /* module default CA file or URI */
    uchar *pszStrmDrvrCRLFile; /* module default CRL file or URI */
    uchar *pszStrmDrvrCAExtraFiles; /* module default extra CA files or URIs */
    uchar *pszStrmDrvrKeyFile; /* module default private key file or URI */
    uchar *pszStrmDrvrCertFile; /* module default certificate file or URI */
    int maxLenSndBuf; /* default max usable length of sendbuf - primarily for testing */
};

static modConfData_t *loadModConf = NULL; /* modConf ptr to use for the current load process */
static modConfData_t *runModConf = NULL; /* modConf ptr to use for the current exec process */


static rsRetVal initTCP(wrkrInstanceData_t *pWrkrData);


BEGINinitConfVars /* (re)set config variables to default values */
    CODESTARTinitConfVars;
    cs.pszTplName = NULL; /* name of the default template to use */
    cs.pszStrmDrvr = NULL; /* name of the stream driver to use */
    cs.iStrmDrvrMode = 0; /* mode for stream driver, driver-dependent (0 mostly means plain tcp) */
    cs.bStrmDrvrModeSet = 0;
    cs.bResendLastOnRecon = 0; /* should the last message be re-sent on a successful reconnect? */
    cs.pszStrmDrvrAuthMode = NULL; /* authentication mode to use */
    cs.pszStrmDrvrRemoteSNI = NULL; /* Remote TLS SNI to use instead of hostname */
    cs.iUDPRebindInterval = 0; /* support for automatic re-binding (load balancers!). 0 - no rebind */
    cs.iTCPRebindInterval = 0; /* support for automatic re-binding (load balancers!). 0 - no rebind */
    cs.pPermPeers = NULL;
    cs.permittedPeersResult = RS_RET_OK;
ENDinitConfVars


static rsRetVal doTryResume(targetData_t *);
static rsRetVal resetConfigVariables(uchar __attribute__((unused)) * pp, void __attribute__((unused)) * pVal);
static rsRetVal doCompressionFinish(targetData_t *);
static rsRetVal TCPSendBuf(targetData_t *, uchar *, unsigned, sbool);

/* this function gets the default template. It coordinates action between
 * old-style and new-style configuration parts.
 */
static uchar *getDfltTpl(void) {
    if (loadModConf != NULL && loadModConf->tplName != NULL)
        return loadModConf->tplName;
    else if (cs.pszTplName == NULL)
        return (uchar *)"RSYSLOG_TraditionalForwardFormat";
    else
        return cs.pszTplName;
}

/**
 * @brief Check whether the effective netstream driver selects the OpenSSL
 * driver.
 * @param drvr Effective netstream driver name, or NULL.
 * @return Non-zero when the effective driver is ``ossl``.
 */
static int isOsslNetstrmDrvr(const uchar *const drvr) {
    return drvr != NULL && !strcasecmp((const char *)drvr, "ossl");
}

/**
 * @brief Check whether a TLS object reference uses a strict PKCS#11 URI.
 * @param ref TLS object reference string, or NULL.
 * @return Non-zero when the reference begins with ``pkcs11:``.
 */
static int isPkcs11UriRef(const uchar *const ref) {
    return ref != NULL && !strncasecmp((const char *)ref, "pkcs11:", sizeof("pkcs11:") - 1);
}

/**
 * @brief Copy a module-scope TLS object default into an action instance.
 *
 * The destination is updated only when the action instance did not already set
 * the corresponding parameter. This preserves the precedence order of action
 * setting over module default over global netstream default.
 */
static rsRetVal ATTR_NONNULL(1) copyModuleTlsDefaultIfUnset(uchar **const ppDst, const uchar *const pSrc) {
    DEFiRet;

    if (*ppDst == NULL && pSrc != NULL) {
        CHKmalloc(*ppDst = ustrdup(pSrc));
    }

finalize_it:
    RETiRet;
}

/**
 * @brief Apply builtin:omfwd module TLS defaults to an action instance.
 *
 * This fills in any unset CA, CRL, key, and certificate references from the
 * current omfwd module configuration, leaving explicitly configured action
 * values untouched. Global netstream defaults remain the final fallback in the
 * driver when both action and module settings are absent.
 *
 * Module defaults are applied only when the effective stream driver supports
 * the corresponding setting. Ordinary filesystem-backed TLS defaults remain
 * available to every TLS-capable driver, but strict ``pkcs11:`` URI defaults
 * are inherited only by ``ossl`` actions. This preserves mixed deployments
 * where ``builtin:omfwd`` provides shared TLS defaults for encrypted
 * forwarding actions, while other omfwd actions in the same configuration
 * still use plain TCP or another TLS driver that cannot resolve PKCS#11
 * objects. Explicit action parameters remain untouched so unsupported
 * action-level settings still fail in the selected driver instead of being
 * silently ignored.
 */
static rsRetVal ATTR_NONNULL() applyModuleTlsDefaults(instanceData *const pData, const modConfData_t *const pModConf) {
    DEFiRet;
    const uchar *const effectiveDrvr = glblGetEffectiveNetstrmDrvr(pModConf->pConf, pData->pszStrmDrvr);
    const int tlsCapable = glblIsTlsCapableNetstrmDrvr(effectiveDrvr);
    const int osslDriver = isOsslNetstrmDrvr(effectiveDrvr);

    if (tlsCapable) {
        if (!isPkcs11UriRef(pModConf->pszStrmDrvrCAFile) || osslDriver) {
            CHKiRet(copyModuleTlsDefaultIfUnset((uchar **)&pData->pszStrmDrvrCAFile, pModConf->pszStrmDrvrCAFile));
        }
        if (!isPkcs11UriRef(pModConf->pszStrmDrvrCRLFile)) {
            CHKiRet(copyModuleTlsDefaultIfUnset((uchar **)&pData->pszStrmDrvrCRLFile, pModConf->pszStrmDrvrCRLFile));
        }
        if (!isPkcs11UriRef(pModConf->pszStrmDrvrKeyFile) || osslDriver) {
            CHKiRet(copyModuleTlsDefaultIfUnset((uchar **)&pData->pszStrmDrvrKeyFile, pModConf->pszStrmDrvrKeyFile));
        }
        if (!isPkcs11UriRef(pModConf->pszStrmDrvrCertFile) || osslDriver) {
            CHKiRet(copyModuleTlsDefaultIfUnset((uchar **)&pData->pszStrmDrvrCertFile, pModConf->pszStrmDrvrCertFile));
        }
    }
    if (osslDriver) {
        CHKiRet(
            copyModuleTlsDefaultIfUnset((uchar **)&pData->pszStrmDrvrCAExtraFiles, pModConf->pszStrmDrvrCAExtraFiles));
    }

finalize_it:
    RETiRet;
}


/* set the default template to be used
 * This is a module-global parameter, and as such needs special handling. It needs to
 * be coordinated with values set via the v2 config system (rsyslog v6+). What we do
 * is we do not permit this directive after the v2 config system has been used to set
 * the parameter.
 */
static rsRetVal setLegacyDfltTpl(void __attribute__((unused)) * pVal, uchar *newVal) {
    DEFiRet;

    if (loadModConf != NULL && loadModConf->tplName != NULL) {
        free(newVal);
        LogError(0, RS_RET_ERR,
                 "omfwd default template already set via module "
                 "global parameter - can no longer be changed");
        ABORT_FINALIZE(RS_RET_ERR);
    }
    free(cs.pszTplName);
    cs.pszTplName = newVal;
finalize_it:
    RETiRet;
}

typedef struct srvRecord_s {
    char host[MAXDNAME];
    uint16_t port;
    uint16_t priority;
    uint16_t weight;
} srvRecord_t;

static void freeConfiguredPorts(instanceData *const pData) {
    if (pData->ports != NULL) {
        for (int j = 0; j < pData->nPorts; ++j) {
            free(pData->ports[j]);
        }
        free(pData->ports);
    }
    pData->ports = NULL;
    pData->nPorts = 0;
}

#ifdef HAVE_RESOLV_NS_INITPARSE
static int compareSrvPriority(const void *lhs, const void *rhs) {
    const srvRecord_t *const left = (const srvRecord_t *)lhs;
    const srvRecord_t *const right = (const srvRecord_t *)rhs;
    if (left->priority == right->priority) return 0;
    return (left->priority < right->priority) ? -1 : 1;
}

static rsRetVal buildSrvTargets(instanceData *const pData, const srvRecord_t *const ordered, const unsigned recCount) {
    unsigned allocated = 0;
    DEFiRet;

    pData->nTargets = (int)recCount;
    pData->nPorts = (int)recCount;
    CHKmalloc(pData->target_name = (char **)calloc(recCount, sizeof(char *)));
    CHKmalloc(pData->ports = (char **)calloc(recCount, sizeof(char *)));

    for (unsigned i = 0; i < recCount; ++i) {
        char portBuf[16];
        if (snprintf(portBuf, sizeof(portBuf), "%u", (unsigned)ordered[i].port) >= (int)sizeof(portBuf)) {
            LogError(0, RS_RET_INTERNAL_ERROR, "omfwd: SRV-discovered port for %s exceeds buffer length",
                     ordered[i].host);
            ABORT_FINALIZE(RS_RET_INTERNAL_ERROR);
        }

        pData->target_name[i] = strdup(ordered[i].host);
        if (pData->target_name[i] == NULL) {
            ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
        }
        pData->ports[i] = strdup(portBuf);
        if (pData->ports[i] == NULL) {
            free(pData->target_name[i]);
            pData->target_name[i] = NULL;
            ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
        }
        ++allocated;
    }

finalize_it:
    if (iRet != RS_RET_OK) {
        if (pData->target_name != NULL) {
            for (unsigned j = 0; j < allocated; ++j) {
                free(pData->target_name[j]);
            }
            free(pData->target_name);
            pData->target_name = NULL;
        }
        if (pData->ports != NULL) {
            for (unsigned j = 0; j < allocated; ++j) {
                free(pData->ports[j]);
            }
            free(pData->ports);
            pData->ports = NULL;
        }
        pData->nTargets = 0;
        pData->nPorts = 0;
    }

    RETiRet;
}

static const char *resolverErrorString(const int err) {
    switch (err) {
        case HOST_NOT_FOUND:
            return "host not found";
        case TRY_AGAIN:
            return "temporary resolver failure";
        case NO_RECOVERY:
            return "unrecoverable resolver failure";
        case NO_DATA:
            return "no data";
    #if defined(NO_ADDRESS) && (!defined(NO_DATA) || (NO_ADDRESS != NO_DATA))
        case NO_ADDRESS:
            return "no address";
    #endif
        default:
            return "unknown resolver error";
    }
}

static rsRetVal initResolverState(res_state *const pres) {
    DEFiRet;

    #ifdef HAVE_RESOLV_RES_N_API
    CHKmalloc(*pres = (res_state)calloc(1, sizeof(struct __res_state)));
    if (res_ninit(*pres) != 0) {
        LogError(0, RS_RET_INTERNAL_ERROR, "omfwd: failed to init resolver state: %s", strerror(errno));
        ABORT_FINALIZE(RS_RET_INTERNAL_ERROR);
    }
    #else
    if (res_init() != 0) {
        LogError(0, RS_RET_INTERNAL_ERROR, "omfwd: failed to init resolver state: %s", strerror(errno));
        ABORT_FINALIZE(RS_RET_INTERNAL_ERROR);
    }
    *pres = &_res;
    #endif

finalize_it:
    RETiRet;
}

static int queryResolverState(res_state const res,
                              const char *const srvName,
                              unsigned char *const answer,
                              const size_t answerSize) {
    #ifdef HAVE_RESOLV_RES_N_API
    return res_nquery(res, srvName, ns_c_in, ns_t_srv, answer, answerSize);
    #else
    (void)res;
    return res_query(srvName, ns_c_in, ns_t_srv, answer, answerSize);
    #endif
}

static void closeResolverState(res_state const res) {
    if (res == NULL) {
        return;
    }
    #ifdef HAVE_RESOLV_RES_N_API
    res_nclose(res);
    free(res);
    #else
    /* Old resolver APIs use global state; musl's implementation is stateless. */
    (void)res;
    #endif
}

static rsRetVal applyResolverOverrides(res_state res) {
    const char *const dnsServerEnv = getenv("RSYSLOG_DNS_SERVER");
    const char *const dnsPortEnv = getenv("RSYSLOG_DNS_PORT");
    const char *dnsServer = dnsServerEnv;
    uint16_t dnsPort = 53;
    const sbool hasDnsPort = (dnsPortEnv != NULL && *dnsPortEnv != '\0');
    DEFiRet;

    if (dnsServer == NULL && dnsPortEnv == NULL) {
        return RS_RET_OK;
    }

    if (hasDnsPort) {
        char *endptr = NULL;
        const unsigned long port = strtoul(dnsPortEnv, &endptr, 10);
        if (dnsPortEnv == endptr || *endptr != '\0' || port == 0 || port > 65535) {
            LogError(0, RS_RET_PARAM_ERROR, "omfwd: RSYSLOG_DNS_PORT must be an integer from 1 to 65535 (got '%s')",
                     dnsPortEnv);
            ABORT_FINALIZE(RS_RET_PARAM_ERROR);
        }
        dnsPort = (uint16_t)port;
    }

    if (dnsServer != NULL && *dnsServer == '\0') {
        LogError(0, RS_RET_PARAM_ERROR,
                 "omfwd: RSYSLOG_DNS_SERVER must be set to an IPv4 address, not an empty string");
        ABORT_FINALIZE(RS_RET_PARAM_ERROR);
    }

    if (dnsServer == NULL) {
        if (hasDnsPort) {
            if (res->nscount == 0) {
                LogError(0, RS_RET_PARAM_ERROR,
                         "omfwd: RSYSLOG_DNS_PORT set but resolver has no configured nameservers");
                ABORT_FINALIZE(RS_RET_PARAM_ERROR);
            }
            for (int idx = 0; idx < res->nscount; ++idx) {
                res->nsaddr_list[idx].sin_port = htons(dnsPort);
            }
        }
        return RS_RET_OK;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(dnsPort);
    if (inet_pton(AF_INET, dnsServer, &addr.sin_addr) != 1) {
        LogError(0, RS_RET_PARAM_ERROR, "omfwd: RSYSLOG_DNS_SERVER must be an IPv4 address (got '%s')", dnsServer);
        ABORT_FINALIZE(RS_RET_PARAM_ERROR);
    }

    res->nsaddr_list[0] = addr;
    res->nscount = 1;

finalize_it:
    RETiRet;
}
#endif

static rsRetVal resolveSrvTargets(instanceData *const pData) {
#ifndef HAVE_RESOLV_NS_INITPARSE
    (void)pData;
    LogError(0, RS_RET_NOT_IMPLEMENTED, "omfwd: DNS SRV lookup is not available (resolver support missing)");
    return RS_RET_NOT_IMPLEMENTED;
#else
    unsigned char answer[4096];
    srvRecord_t *records = NULL;
    srvRecord_t *ordered = NULL;
    res_state res = NULL;
    unsigned recCount = 0;
    unsigned recCap = 0;
    DEFiRet;

    const char *const proto = (pData->protocol == FORW_TCP) ? "tcp" : "udp";
    char srvName[2 * MAXDNAME];
    if (snprintf(srvName, sizeof(srvName), "_syslog._%s.%s", proto, pData->targetSrv) >= (int)sizeof(srvName)) {
        LogError(0, RS_RET_PARAM_ERROR, "omfwd: targetSrv value '%s' is too long", pData->targetSrv);
        ABORT_FINALIZE(RS_RET_PARAM_ERROR);
    }

    CHKiRet(initResolverState(&res));

    CHKiRet(applyResolverOverrides(res));

    const int ansLen = queryResolverState(res, srvName, answer, sizeof(answer));
    if (ansLen < 0) {
        LogError(0, RS_RET_PARAM_ERROR, "omfwd: failed to resolve SRV records for '%s': %s", srvName,
                 resolverErrorString(res->res_h_errno));
        ABORT_FINALIZE(RS_RET_PARAM_ERROR);
    }

    if ((size_t)ansLen > sizeof(answer)) {
        LogError(0, RS_RET_PARAM_ERROR, "omfwd: incomplete SRV response for %s", srvName);
        ABORT_FINALIZE(RS_RET_PARAM_ERROR);
    }
    ns_msg handle;
    if (ns_initparse(answer, ansLen, &handle) != 0) {
        LogError(0, RS_RET_INTERNAL_ERROR, "omfwd: failed to parse SRV response for '%s'", srvName);
        ABORT_FINALIZE(RS_RET_INTERNAL_ERROR);
    }

    const int ancount = ns_msg_count(handle, ns_s_an);
    for (int i = 0; i < ancount; ++i) {
        ns_rr rr;
        if (ns_parserr(&handle, ns_s_an, i, &rr) != 0) continue;
        if (ns_rr_type(rr) != ns_t_srv || ns_rr_rdlen(rr) < 6) continue;

        char targetName[MAXDNAME];
        if (ns_name_uncompress(ns_msg_base(handle), ns_msg_end(handle), ns_rr_rdata(rr) + 6, targetName,
                               sizeof(targetName)) < 0) {
            continue;
        }

        srvRecord_t record;
        memset(&record, 0, sizeof(record));
        record.priority = ns_get16(ns_rr_rdata(rr));
        record.weight = ns_get16(ns_rr_rdata(rr) + 2);
        record.port = ns_get16(ns_rr_rdata(rr) + 4);

        size_t hostLen = strlen(targetName);
        if (hostLen > 0 && targetName[hostLen - 1] == '.') {
            targetName[hostLen - 1] = '\0';
            --hostLen;
        }

        if (hostLen >= sizeof(record.host)) {
            LogError(0, RS_RET_PARAM_ERROR, "omfwd: SRV target name '%s' exceeds supported length", targetName);
            continue;
        }

        memcpy(record.host, targetName, hostLen + 1);

        if (recCount == recCap) {
            const unsigned nextCap = (recCap == 0) ? 4 : (recCap * 2);
            srvRecord_t *const tmp = (srvRecord_t *)realloc(records, nextCap * sizeof(srvRecord_t));
            if (tmp == NULL) {
                ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
            }
            records = tmp;
            recCap = nextCap;
        }
        records[recCount++] = record;
    }

    if (recCount == 0) {
        LogError(0, RS_RET_NOT_FOUND, "omfwd: no usable SRV records found for '%s'", srvName);
        ABORT_FINALIZE(RS_RET_NOT_FOUND);
    }

    qsort(records, recCount, sizeof(srvRecord_t), compareSrvPriority);

    CHKmalloc(ordered = (srvRecord_t *)calloc(recCount, sizeof(srvRecord_t)));
    unsigned outIdx = 0;
    for (unsigned idx = 0; idx < recCount;) {
        const uint16_t priority = records[idx].priority;
        unsigned grpStart = idx;
        while (idx < recCount && records[idx].priority == priority) {
            ++idx;
        }

        const unsigned grpCount = idx - grpStart;
        /*!\brief Allocate per-priority usage bitmap during SRV ordering.
         * This runs once during config parsing, so the transient allocation is acceptable.
         */
        unsigned char *used = NULL;
        CHKmalloc(used = (unsigned char *)calloc(grpCount, sizeof(unsigned char)));
        unsigned remaining = grpCount;
        uint32_t totalWeight = 0;
        for (unsigned j = 0; j < grpCount; ++j) {
            totalWeight += records[grpStart + j].weight;
        }
        if (grpCount > 1) {
            seedRandomNumber();
        }
        while (remaining > 0) {
            unsigned selected = 0;
            if (totalWeight == 0) {
                const unsigned pick = (unsigned)((unsigned long)randomNumber() % remaining);
                unsigned seen = 0;
                for (unsigned j = 0; j < grpCount; ++j) {
                    if (used[j]) continue;
                    if (seen == pick) {
                        selected = j;
                        break;
                    }
                    ++seen;
                }
            } else {
                const uint32_t pick = (uint32_t)((unsigned long)randomNumber() % totalWeight);
                uint32_t running = 0;
                for (unsigned j = 0; j < grpCount; ++j) {
                    if (used[j]) continue;
                    running += records[grpStart + j].weight;
                    if (pick < running) {
                        selected = j;
                        break;
                    }
                }
            }

            ordered[outIdx++] = records[grpStart + selected];
            used[selected] = 1;
            if (totalWeight > 0) {
                const uint32_t pickedWeight = records[grpStart + selected].weight;
                totalWeight = (pickedWeight >= totalWeight) ? 0 : (totalWeight - pickedWeight);
            }
            --remaining;
        }
        free(used);
    }

    CHKiRet(buildSrvTargets(pData, ordered, outIdx));

finalize_it:
    free(records);
    free(ordered);
    closeResolverState(res);
    RETiRet;
#endif
}

static void DestructTargetData(targetData_t *const pTarget, const sbool bIsRebind) {
    if (pTarget->bInDestruct) {
        return;
    }

    pTarget->bInDestruct = RSTRUE;
    if (pTarget->bIsConnected && pTarget->offsSndBuf != 0) {
        rsRetVal localRet = TCPSendBuf(pTarget, pTarget->sndBuf, pTarget->offsSndBuf, IS_FLUSH);
        if (localRet == RS_RET_OK || localRet == RS_RET_DEFER_COMMIT || localRet == RS_RET_PREVIOUS_COMMITTED) {
            pTarget->offsSndBuf = 0;
            pTarget->offs_snd_buf_tx_start = 0;
            pTarget->hash_write_pending = 0;
        }
    }

    doCompressionFinish(pTarget);

    if (pTarget->pNetstrm != NULL) {
        netstrm.Destruct(&pTarget->pNetstrm);
    }
    if (pTarget->pNS != NULL) {
        netstrms.Destruct(&pTarget->pNS);
    }
    if (pTarget->pSockArray != NULL) {
        net.closeUDPListenSockets(pTarget->pSockArray);
        pTarget->pSockArray = NULL;
    }
    free(pTarget->pSockFamilies);
    pTarget->pSockFamilies = NULL;
    while (pTarget->udpSourceSockets != NULL) {
        udpSourceSocket_t *const next = pTarget->udpSourceSockets->next;
        close(pTarget->udpSourceSockets->fd);
        free(pTarget->udpSourceSockets);
        pTarget->udpSourceSockets = next;
    }
    if (pTarget->f_addr != NULL) {
        net.netns_freeaddrinfo(pTarget->f_addr);
        pTarget->f_addr = NULL;
    }

    if (bIsRebind) {
        pTarget->ttResume = 0;
    } else {
        /* set resume time for interal retries */
        datetime.GetTime(&pTarget->ttResume);
        pTarget->ttResume += pTarget->pData->poolResumeInterval;
    }
    pTarget->bIsConnected = 0;
    pTarget->hash_write_pending = 0;
    pTarget->oversize_owed_len = 0;
    pTarget->partial_sent = 0;
    pTarget->bInDestruct = RSFALSE;
    DBGPRINTF("omfwd: DestructTargetData: %p %s:%s, connected %d, ttResume %lld\n", pTarget, pTarget->target_name,
              pTarget->port, pTarget->bIsConnected, (long long)pTarget->ttResume);
}

/* destruct the helper objects
 * This, for example, is needed after something went wrong.
 * This function is void because it "can not" fail.
 * rgerhards, 2008-06-04
 * Note that we DO NOT discard the current buffer contents
 * (if any). This permits us to save data between sessions. In
 * the worst case, some duplication occurs, but we do not
 * loose data.
 */
static void DestructInstanceData(wrkrInstanceData_t *pWrkrData, const sbool bIsRebind) {
    LogMsg(0, RS_RET_DEBUG, LOG_DEBUG, "omfwd: Destructing target pool of %d targets (DestructInstanceData)",
           pWrkrData->pData->nTargets);
    for (int j = 0; j < pWrkrData->pData->nTargets; ++j) {
        DestructTargetData(&(pWrkrData->target[j]), bIsRebind);
    }
}


BEGINbeginCnfLoad
    CODESTARTbeginCnfLoad;
    loadModConf = pModConf;
    /* legacy $... settings start from the defaults in every config */
    resetConfigVariables(NULL, NULL);
    pModConf->pConf = pConf;
    pModConf->tplName = NULL;
    pModConf->pszStrmDrvrCAFile = NULL;
    pModConf->pszStrmDrvrCRLFile = NULL;
    pModConf->pszStrmDrvrCAExtraFiles = NULL;
    pModConf->pszStrmDrvrKeyFile = NULL;
    pModConf->pszStrmDrvrCertFile = NULL;
    pModConf->maxLenSndBuf = -1;
ENDbeginCnfLoad

BEGINsetModCnf
    int i;
    CODESTARTsetModCnf;
    const struct cnfparamvals *const __restrict__ pvals = nvlstGetParams(lst, &modpblk, NULL);
    if (pvals == NULL) {
        ABORT_FINALIZE(RS_RET_MISSING_CNFPARAMS);
    }

    if (Debug) {
        dbgprintf("module (global) param blk for omfwd:\n");
        cnfparamsPrint(&modpblk, pvals);
    }

    for (i = 0; i < modpblk.nParams; ++i) {
        if (!pvals[i].bUsed) continue;
        if (!strcmp(modpblk.descr[i].name, "template")) {
            CHKmalloc(loadModConf->tplName = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
            if (cs.pszTplName != NULL) {
                LogError(0, RS_RET_DUP_PARAM,
                         "omfwd: warning: default template "
                         "was already set via legacy directive - may lead to inconsistent "
                         "results.");
            }
        } else if (!strcmp(modpblk.descr[i].name, "iobuffer.maxsize")) {
            const int newLen = (int)pvals[i].val.d.n;
            if (newLen > SNDBUF_FIXED_BUFFER_SIZE) {
                LogMsg(0, RS_RET_PARAM_ERROR, LOG_WARNING,
                       "omfwd: module parameter \"iobuffer.maxsize\" specified larger "
                       "than actual buffer size (%d bytes) - ignored",
                       SNDBUF_FIXED_BUFFER_SIZE);
            } else {
                if (newLen > 0) {
                    loadModConf->maxLenSndBuf = newLen;
                }
            }
        } else if (!strcmp(modpblk.descr[i].name, "streamdriver.cafile")) {
            free(loadModConf->pszStrmDrvrCAFile);
            CHKmalloc(loadModConf->pszStrmDrvrCAFile = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(modpblk.descr[i].name, "streamdriver.crlfile")) {
            free(loadModConf->pszStrmDrvrCRLFile);
            CHKmalloc(loadModConf->pszStrmDrvrCRLFile = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(modpblk.descr[i].name, "streamdriver.caextrafiles")) {
            free(loadModConf->pszStrmDrvrCAExtraFiles);
            CHKmalloc(loadModConf->pszStrmDrvrCAExtraFiles = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(modpblk.descr[i].name, "streamdriver.keyfile")) {
            free(loadModConf->pszStrmDrvrKeyFile);
            CHKmalloc(loadModConf->pszStrmDrvrKeyFile = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(modpblk.descr[i].name, "streamdriver.certfile")) {
            free(loadModConf->pszStrmDrvrCertFile);
            CHKmalloc(loadModConf->pszStrmDrvrCertFile = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else {
            LogMsg(0, RS_RET_INTERNAL_ERROR, LOG_ERR, "omfwd: internal error, non-handled param '%s' in beginCnfLoad",
                   modpblk.descr[i].name);
        }
    }
finalize_it:
    if (pvals != NULL) cnfparamvalsDestruct(pvals, &modpblk);
ENDsetModCnf

BEGINendCnfLoad
    CODESTARTendCnfLoad;
    loadModConf = NULL; /* done loading */
    /* free legacy config vars */
    free(cs.pszTplName);
    cs.pszTplName = NULL;
ENDendCnfLoad

BEGINcheckCnf
    CODESTARTcheckCnf;
ENDcheckCnf

BEGINactivateCnf
    CODESTARTactivateCnf;
    runModConf = pModConf;
ENDactivateCnf

BEGINfreeCnf
    CODESTARTfreeCnf;
    free(pModConf->tplName);
    free(pModConf->pszStrmDrvrCAFile);
    free(pModConf->pszStrmDrvrCRLFile);
    free(pModConf->pszStrmDrvrCAExtraFiles);
    free(pModConf->pszStrmDrvrKeyFile);
    free(pModConf->pszStrmDrvrCertFile);
ENDfreeCnf

BEGINcreateInstance
    CODESTARTcreateInstance;
    /* We always have at least one target and port */
    pData->nTargets = 1;
    pData->nActiveTargets = 0;
    INIT_ATOMIC_HELPER_MUT(pData->mut_nActiveTargets);
    pData->nPorts = 1;
    pData->num_tpls = 1; /* one message template unless pool.hashkey adds a 2nd */
    pData->pool_policy = POOL_RR;
    pData->target_name = NULL;
    if (cs.pszStrmDrvr != NULL) CHKmalloc(pData->pszStrmDrvr = (uchar *)strdup((char *)cs.pszStrmDrvr));
    pData->bStrmDrvrModeSet = cs.bStrmDrvrModeSet;
    if (cs.pszStrmDrvrAuthMode != NULL)
        CHKmalloc(pData->pszStrmDrvrAuthMode = (uchar *)strdup((char *)cs.pszStrmDrvrAuthMode));
    if (cs.pszStrmDrvrRemoteSNI != NULL)
        CHKmalloc(pData->pszStrmDrvrRemoteSNI = (uchar *)strdup((char *)cs.pszStrmDrvrRemoteSNI));
finalize_it:
ENDcreateInstance


/* Among others, all worker-specific targets are initialized here.
 */
BEGINcreateWrkrInstance
    CODESTARTcreateWrkrInstance;
    time_t ttNow;

    datetime.GetTime(&ttNow);
    ttNow--; /* make sure it is expired */

    assert(pData->nTargets > 0);
    pWrkrData->actualTarget = 0;
    pWrkrData->wrkrID = wrkrID++;
    CHKmalloc(pWrkrData->target = (targetData_t *)calloc(pData->nTargets, sizeof(targetData_t)));
    for (int i = 0; i < pData->nTargets; ++i) {
        pWrkrData->target[i].pData = pWrkrData->pData;
        pWrkrData->target[i].pWrkrData = pWrkrData;
        pWrkrData->target[i].target_name = pData->target_name[i];
        pWrkrData->target[i].pTargetStats = &(pData->target_stats[i]);
        /* if insufficient ports are configured, we use ports[0] for the
         * missing ports.
         */
        pWrkrData->target[i].port = pData->ports[(i < pData->nPorts) ? i : 0];
        pWrkrData->target[i].maxLenSndBuf =
            (runModConf->maxLenSndBuf == -1) ? SNDBUF_FIXED_BUFFER_SIZE : runModConf->maxLenSndBuf;
        pWrkrData->target[i].bInDestruct = RSFALSE;
        pWrkrData->target[i].offsSndBuf = 0;
        pWrkrData->target[i].offs_snd_buf_tx_start = 0;
        pWrkrData->target[i].hash_write_pending = 0;
        pWrkrData->target[i].ttResume = ttNow;
    }
    iRet = initTCP(pWrkrData);
    LogMsg(0, RS_RET_DEBUG, LOG_DEBUG, "omfwd: worker with id %u initialized", pWrkrData->wrkrID);
finalize_it:
ENDcreateWrkrInstance


BEGINisCompatibleWithFeature
    CODESTARTisCompatibleWithFeature;
    if (eFeat == sFEATURERepeatedMsgReduction) iRet = RS_RET_OK;
    if (eFeat == sFEATURERepeatableConfigLoad) iRet = RS_RET_OK;
ENDisCompatibleWithFeature


BEGINsetActionInfo
    CODESTARTsetActionInfo;
    pData->pAction = pAction;
ENDsetActionInfo

/**
 * @brief Release all action-instance resources owned by an omfwd action.
 *
 * This includes transport-related configuration strings, dynamically
 * allocated target metadata, TLS object paths or URIs, and the optional
 * action-level template name used when building the output message stream.
 */
BEGINfreeInstance
    CODESTARTfreeInstance;
    free(pData->tplName);
    free(pData->pszStrmDrvr);
    free(pData->pszStrmDrvrAuthMode);
    free(pData->pszStrmDrvrPermitExpiredCerts);
    free(pData->pszStrmDrvrRemoteSNI);
    free(pData->gnutlsPriorityString);
    free(pData->targetSrv);
    free(pData->network_namespace);
    if (pData->ports != NULL) { /* could happen in error case (very unlikely) */
        for (int j = 0; j < pData->nPorts; ++j) {
            free(pData->ports[j]);
        }
        free(pData->ports);
    }
    if (pData->target_stats != NULL) {
        for (int j = 0; j < pData->nTargets; ++j) {
            free(pData->target_name[j]);
            if (pData->target_stats[j].stats != NULL) statsobj.Destruct(&(pData->target_stats[j].stats));
        }
        free(pData->target_stats);
    }
    free(pData->target_name);
    net.source_policy_destruct(&pData->source_policy);
    free(pData->udp_source_name);
    free(pData->device);
    free((void *)pData->pszStrmDrvrCAFile);
    free((void *)pData->pszStrmDrvrCRLFile);
    free((void *)pData->pszStrmDrvrCAExtraFiles);
    free((void *)pData->pszStrmDrvrKeyFile);
    free((void *)pData->pszStrmDrvrCertFile);
    free(pData->pszRatelimitName);
    free(pData->pool_hash_key_tpl);
    net.DestructPermittedPeers(&pData->pPermPeers);
    if (pData->ratelimiter != NULL) {
        ratelimitDestruct(pData->ratelimiter);
        pData->ratelimiter = NULL;
    }
    DESTROY_ATOMIC_HELPER_MUT(pData->mut_nActiveTargets);

ENDfreeInstance


BEGINfreeWrkrInstance
    CODESTARTfreeWrkrInstance;
    LogMsg(0, RS_RET_DEBUG, LOG_DEBUG, "omfwd: [wrkr %u/%" PRIuPTR "] Destructing worker instance", pWrkrData->wrkrID,
           (uintptr_t)pthread_self());

    DestructInstanceData(pWrkrData, 0);

    if (pWrkrData->pData->protocol == FORW_TCP) {
        for (int i = 0; i < pWrkrData->pData->nTargets; ++i) {
            tcpclt.Destruct(&pWrkrData->target[i].pTCPClt);
            free(pWrkrData->target[i].oversize_buf);
        }
    }
    free(pWrkrData->target); /* note: this frees all target memory,calloc()ed array! */
ENDfreeWrkrInstance


BEGINdbgPrintInstInfo
    CODESTARTdbgPrintInstInfo;
    dbgprintf("omfwd\n");
ENDdbgPrintInstInfo


/* Send a message via UDP
 * rgehards, 2007-12-20
 */
#define UDP_MAX_MSGSIZE 65507 /* limit per RFC definition */

/**
 * @brief Return or lazily create a worker-owned UDP socket for a source entry.
 * @param pTarget Worker-local target state containing the socket cache.
 * @param source Borrowed entry from the action's immutable source policy.
 * @return Cached or newly created socket descriptor, or -1 on failure.
 * @details Cache nodes and descriptors are owned by @p pTarget and released by
 *        DestructTargetData(). Entry pointers remain owned by the action policy.
 */
static int get_udp_source_socket(targetData_t *const pTarget, const net_source_entry_t *const source) {
    for (udpSourceSocket_t *socket = pTarget->udpSourceSockets; socket != NULL; socket = socket->next) {
        if (socket->source == source) {
            return socket->fd;
        }
    }

    udpSourceSocket_t *created = calloc(1, sizeof(*created));
    if (created == NULL) {
        return -1;
    }
    created->fd = -1;
    instanceData *const pData = pTarget->pData;
    if (net.create_udp_source_socket(&created->fd, source, pData->UDPSendBuf, pData->ipfreebind, pData->device,
                                     pData->network_namespace) != RS_RET_OK) {
        free(created);
        return -1;
    }
    created->source = source;
    created->next = pTarget->udpSourceSockets;
    pTarget->udpSourceSockets = created;
    return created->fd;
}

/**
 * @brief Send one datagram through a specific UDP socket.
 * @param stats Target counters updated after a successful send.
 * @param socket Socket descriptor used for sendto().
 * @param msg Message bytes to send.
 * @param len Number of bytes in @p msg.
 * @param destination Destination socket address.
 * @param destinationLength Size of @p destination.
 * @param sent Output containing the final sendto() result.
 * @param reInit Set true after a non-EMSGSIZE send failure.
 * @param lastErrno Output containing the final socket error.
 * @param lastSocket Output containing the descriptor that failed.
 * @return RSTRUE after a successful datagram send, otherwise RSFALSE.
 * @details EMSGSIZE causes bounded payload truncation and retry, preserving
 *        the historical omfwd UDP behavior.
 */
static sbool send_udp_socket(targetStats_t *const stats,
                             int socket,
                             const uchar *const msg,
                             size_t len,
                             const struct sockaddr *const destination,
                             socklen_t destinationLength,
                             ssize_t *const sent,
                             sbool *const reInit,
                             int *const lastErrno,
                             int *const lastSocket) {
    size_t lenThisTry = len;
    while (1) {
        *sent = sendto(socket, msg, lenThisTry, 0, destination, destinationLength);
        const int sendErrno = errno;
        if (*sent == (ssize_t)lenThisTry) {
            ATOMIC_ADD_uint64(&stats->sentBytes, &stats->mut_sentBytes, lenThisTry);
            return RSTRUE;
        }
        if (sendErrno == EMSGSIZE && lenThisTry > 512) {
            const size_t newlen = lenThisTry > 1024 ? lenThisTry - 1024 : 512;
            LogError(0, RS_RET_UDP_MSGSIZE_TOO_LARGE,
                     "omfwd/udp: message size %u is too large for this system; truncating to %u and retrying",
                     (unsigned)lenThisTry, (unsigned)newlen);
            lenThisTry = newlen;
            continue;
        }
        *reInit = RSTRUE;
        *lastErrno = sendErrno;
        *lastSocket = socket;
        LogError(sendErrno, RS_RET_ERR_UDPSEND, "omfwd/udp: socket %d: sendto() error", socket);
        return RSFALSE;
    }
}

static rsRetVal UDPSend(wrkrInstanceData_t *__restrict__ const pWrkrData, uchar *__restrict__ const msg, size_t len) {
    DEFiRet;
    struct addrinfo *r;
    ssize_t lsent = 0;
    sbool bSendSuccess;
    sbool reInit = RSFALSE;
    int lasterrno = ENOENT;
    int lasterr_sock = -1;
    targetData_t *const pTarget = &(pWrkrData->target[0]);
    targetStats_t *const pTargetStats = &(pWrkrData->pData->target_stats[0]);

    if (pWrkrData->pData->iRebindInterval && (pTarget->nXmit++ % pWrkrData->pData->iRebindInterval == 0)) {
        dbgprintf("omfwd dropping UDP 'connection' (as configured)\n");
        pTarget->nXmit = 1; /* else we have an addtl wrap at 2^31-1 */
        DestructTargetData(pTarget, 1);
    }

    if (!pTarget->bIsConnected) {
        CHKiRet(doTryResume(pTarget)); /* for UDP, we have only a single target! */
    }

    if (!pTarget->bIsConnected) {
        FINALIZE;
    }


    if (len > UDP_MAX_MSGSIZE) {
        LogError(0, RS_RET_UDP_MSGSIZE_TOO_LARGE,
                 "omfwd/udp: message is %u "
                 "bytes long, but UDP can send at most %d bytes (by RFC limit) "
                 "- truncating message",
                 (unsigned)len, UDP_MAX_MSGSIZE);
        len = UDP_MAX_MSGSIZE;
    }

    /* we need to track if we have success sending to the remote
     * peer. Success is indicated by at least one sendto() call
     * succeeding. We track this be bSendSuccess. We can not simply
     * rely on lsent, as a call might initially work, but a later
     * call fails. Then, lsent has the error status, even though
     * the sendto() succeeded. -- rgerhards, 2007-06-22
     */
    bSendSuccess = RSFALSE;
    for (r = pTarget->f_addr; r; r = r->ai_next) {
        sbool sentToDestination = RSFALSE;
        if (pWrkrData->pData->source_policy == NULL) {
            for (int i = 0; !sentToDestination && i < *pTarget->pSockArray; ++i) {
                if (pTarget->pSockFamilies != NULL && pTarget->pSockFamilies[i] != r->ai_family) {
                    continue;
                }
                sentToDestination = send_udp_socket(pTargetStats, pTarget->pSockArray[i + 1], msg, len, r->ai_addr,
                                                    r->ai_addrlen, &lsent, &reInit, &lasterrno, &lasterr_sock);
            }
        } else {
            const net_source_entry_t *source = NULL;
            while (!sentToDestination &&
                   (source = net.source_policy_select(pWrkrData->pData->source_policy, r->ai_addr, source)) != NULL) {
                const int socket = get_udp_source_socket(pTarget, source);
                if (socket < 0) {
                    lasterrno = errno == 0 ? EADDRNOTAVAIL : errno;
                    lasterr_sock = -1;
                    continue;
                }
                sentToDestination = send_udp_socket(pTargetStats, socket, msg, len, r->ai_addr, r->ai_addrlen, &lsent,
                                                    &reInit, &lasterrno, &lasterr_sock);
            }
        }
        if (sentToDestination) {
            bSendSuccess = RSTRUE;
        }
        if (sentToDestination && !pWrkrData->pData->bSendToAll) {
            break;
        }
    }

    /* Refresh the destination on retry, including when no source could bind. */
    if (reInit == RSTRUE || bSendSuccess == RSFALSE) {
        DestructTargetData(pTarget, 0);
    }

    /* finished looping */
    if (bSendSuccess == RSTRUE) {
        if (pWrkrData->pData->iUDPSendDelay > 0) {
            srSleep(pWrkrData->pData->iUDPSendDelay / 1000000, pWrkrData->pData->iUDPSendDelay % 1000000);
        }
    } else {
        LogError(lasterrno, RS_RET_ERR_UDPSEND, "omfwd: socket %d: error %d sending via udp", lasterr_sock, lasterrno);
        iRet = RS_RET_SUSPENDED;
    }

finalize_it:
    RETiRet;
}


/* set the permitted peers -- rgerhards, 2008-05-19
 */
static rsRetVal setPermittedPeer(void __attribute__((unused)) * pVal, uchar *pszID) {
    DEFiRet;
    iRet = net.AddPermittedPeer(&cs.pPermPeers, pszID);
    if (cs.permittedPeersResult == RS_RET_OK) cs.permittedPeersResult = iRet;
    free(pszID); /* the handler owns this string, including construction failure */
    RETiRet;
}


/* CODE FOR SENDING TCP MESSAGES */

/* This is a common function so that we can emit consistent error
 * messages whenever we have trouble with a connection, e.g. when
 * sending or checking if it's broken.
 */
static void emitConnectionErrorMsg(const targetData_t *const pTarget, const rsRetVal iRet) {
    wrkrInstanceData_t *pWrkrData = (wrkrInstanceData_t *)pTarget->pWrkrData;

    if (iRet == RS_RET_IO_ERROR || iRet == RS_RET_PEER_CLOSED_CONN) {
        static unsigned int conErrCnt = 0;
        const int skipFactor = pWrkrData->pData->iConErrSkip;

        const char *actualErrMsg;
        if (iRet == RS_RET_PEER_CLOSED_CONN) {
            actualErrMsg = "remote server closed connection. ";
        } else {
            actualErrMsg =
                "we had a generic or IO error with the remote server. "
                "The actual error message should already have been provided. ";
        }
        if (skipFactor <= 1) {
            /* All the connection errors are printed. */
            LogError(0, iRet,
                     "omfwd: [wrkr %u/%" PRIuPTR
                     "] %s Server is %s:%s. "
                     "This can be caused by the remote server or an interim system like a load "
                     "balancer or firewall. Rsyslog will re-open the connection if configured "
                     "to do so.",
                     pTarget->pWrkrData->wrkrID, (uintptr_t)pthread_self(), actualErrMsg, pTarget->target_name,
                     pTarget->port);
        } else if ((conErrCnt++ % skipFactor) == 0) {
            /* Every N'th error message is printed where N is a skipFactor. */
            LogError(0, iRet,
                     "omfwd: [wrkr %u] %s Server is %s:%s. "
                     "This can be caused by the remote server or an interim system like a load "
                     "balancer or firewall. Rsyslog will re-open the connection if configured "
                     "to do so. Note that the next %d connection error messages will be "
                     "skipped.",
                     pTarget->pWrkrData->wrkrID, actualErrMsg, pTarget->target_name, pTarget->port, skipFactor - 1);
        }
    } else {
        LogError(0, iRet, "omfwd: TCPSendBuf error %d, destruct TCP Connection to %s:%s", iRet, pTarget->target_name,
                 pTarget->port);
    }
}


/* hack to check connections for plain tcp syslog - see ptcp driver for details */
static rsRetVal CheckConnection(targetData_t *const pTarget) {
    DEFiRet;

    if ((pTarget->pData->protocol == FORW_TCP) && (pTarget->pData->bExtendedConnCheck)) {
        CHKiRet(netstrm.CheckConnection(pTarget->pNetstrm));
    }

finalize_it:
    if (iRet != RS_RET_OK) {
        emitConnectionErrorMsg(pTarget, iRet);
        if (!pTarget->bInDestruct) {
            DestructTargetData(pTarget, 0);
        }
        iRet = RS_RET_SUSPENDED;
    }
    RETiRet;
}


static rsRetVal TCPSendBufUncompressed(targetData_t *const pTarget, uchar *const buf, const unsigned len) {
    DEFiRet;
    unsigned alreadySent;
    ssize_t lenSend;
    sbool bNotRepeated = 0; /* the drop below is already logged */

    alreadySent = 0;
    if (pTarget->partial_sent != 0) {
        if (buf != pTarget->partial_buf || len <= pTarget->partial_sent) {
            bNotRepeated = 1;
            LogMsg(0, RS_RET_SUSPENDED, LOG_WARNING,
                   "omfwd: target %s:%s owes the rest of a partly sent write that the next send does "
                   "not repeat, dropping the connection",
                   pTarget->target_name, pTarget->port);
            pTarget->partial_sent = 0;
            ABORT_FINALIZE(RS_RET_SUSPENDED);
        }
        alreadySent = pTarget->partial_sent;
        pTarget->partial_sent = 0;
    }
    if (pTarget->pData->bExtendedConnCheck) {
        CHKiRet(netstrm.CheckConnection(pTarget->pNetstrm));
        /* hack for plain tcp syslog - see ptcp driver for details */
    }

    while (alreadySent != len) {
        lenSend = len - alreadySent;
        iRet = netstrm.Send(pTarget->pNetstrm, buf + alreadySent, &lenSend);
        if (iRet == RS_RET_RETRY) {
            if (alreadySent != 0 && pTarget->pData->pool_policy == POOL_HASH) {
                pTarget->partial_buf = buf;
                pTarget->partial_sent = alreadySent;
            }
            ABORT_FINALIZE(iRet);
        }
        CHKiRet(iRet);
        DBGPRINTF("omfwd: TCP sent %zd bytes, requested %u\n", lenSend, len - alreadySent);
        alreadySent += lenSend;
    }

    ATOMIC_ADD_uint64(&pTarget->pTargetStats->sentBytes, &pTarget->pTargetStats->mut_sentBytes, len);

finalize_it:
    if (iRet != RS_RET_OK) {
        if (iRet == RS_RET_RETRY) {
            DBGPRINTF("omfwd: TCP send deferred for retry\n");
        } else {
            if (!bNotRepeated) emitConnectionErrorMsg(pTarget, iRet);
            if (!pTarget->bInDestruct) {
                DestructTargetData(pTarget, 0);
            }
            iRet = RS_RET_SUSPENDED;
        }
    }
    RETiRet;
}

static rsRetVal TCPSendBufCompressedZlib(targetData_t *pTarget, uchar *const buf, unsigned len, sbool bIsFlush) {
    wrkrInstanceData_t *const pWrkrData = (wrkrInstanceData_t *)pTarget->pWrkrData;
    int zRet; /* zlib return state */
    unsigned outavail;
    uchar zipBuf[32 * 1024];
    int op;
    DEFiRet;

    if (!pTarget->bzInitDone) {
        /* allocate deflate state */
        pTarget->zstrm.zalloc = Z_NULL;
        pTarget->zstrm.zfree = Z_NULL;
        pTarget->zstrm.opaque = Z_NULL;
        /* see note in file header for the params we use with deflateInit2() */
        zRet = deflateInit(&pTarget->zstrm, pWrkrData->pData->compressionLevel);
        if (zRet != Z_OK) {
            DBGPRINTF("error %d returned from zlib/deflateInit()\n", zRet);
            ABORT_FINALIZE(RS_RET_ZLIB_ERR);
        }
        pTarget->bzInitDone = RSTRUE;
    }

    /* now doing the compression */
    pTarget->zstrm.next_in = (Bytef *)buf;
    pTarget->zstrm.avail_in = len;
    if (pWrkrData->pData->strmCompFlushOnTxEnd && bIsFlush)
        op = Z_SYNC_FLUSH;
    else
        op = Z_NO_FLUSH;
    /* run deflate() on buffer until everything has been compressed */
    do {
        DBGPRINTF("omfwd: in deflate() loop, avail_in %d, total_in %ld, isFlush %d\n", pTarget->zstrm.avail_in,
                  pTarget->zstrm.total_in, bIsFlush);
        pTarget->zstrm.avail_out = sizeof(zipBuf);
        pTarget->zstrm.next_out = zipBuf;
        zRet = deflate(&pTarget->zstrm, op); /* no bad return value */
        DBGPRINTF("after deflate, ret %d, avail_out %d\n", zRet, pTarget->zstrm.avail_out);
        outavail = sizeof(zipBuf) - pTarget->zstrm.avail_out;
        if (outavail != 0) {
            CHKiRet(TCPSendBufUncompressed(pTarget, zipBuf, outavail));
        }
    } while (pTarget->zstrm.avail_out == 0);

finalize_it:
    RETiRet;
}

static rsRetVal TCPSendBufCompressedZstd(targetData_t *pTarget, uchar *const buf, unsigned len, sbool bIsFlush) {
#ifdef ENABLE_LIBZSTD
    wrkrInstanceData_t *const pWrkrData = (wrkrInstanceData_t *)pTarget->pWrkrData;
    uchar zipBuf[32 * 1024];
    DEFiRet;

    if (!pTarget->bzInitDone) {
        pTarget->zstdCctx = ZSTD_createCCtx();
        if (pTarget->zstdCctx == NULL) {
            LogError(0, RS_RET_ZLIB_ERR, "omfwd: error creating zstd compression context");
            ABORT_FINALIZE(RS_RET_ZLIB_ERR);
        }
        size_t zRet =
            ZSTD_CCtx_setParameter(pTarget->zstdCctx, ZSTD_c_compressionLevel, pWrkrData->pData->compressionLevel);
        if (ZSTD_isError(zRet)) {
            LogError(0, RS_RET_ZLIB_ERR, "omfwd: error setting zstd compression level: %s", ZSTD_getErrorName(zRet));
            ZSTD_freeCCtx(pTarget->zstdCctx);
            pTarget->zstdCctx = NULL;
            ABORT_FINALIZE(RS_RET_ZLIB_ERR);
        }
        pTarget->bzInitDone = RSTRUE;
    }

    ZSTD_inBuffer input = {buf, len, 0};
    const ZSTD_EndDirective op = (pWrkrData->pData->strmCompFlushOnTxEnd && bIsFlush) ? ZSTD_e_flush : ZSTD_e_continue;

    size_t remaining;
    do {
        ZSTD_outBuffer output = {zipBuf, sizeof(zipBuf), 0};
        remaining = ZSTD_compressStream2(pTarget->zstdCctx, &output, &input, op);
        if (ZSTD_isError(remaining)) {
            LogError(0, RS_RET_ZLIB_ERR, "omfwd: error returned from ZSTD_compressStream2(): %s",
                     ZSTD_getErrorName(remaining));
            ABORT_FINALIZE(RS_RET_ZLIB_ERR);
        }
        if (output.pos != 0) {
            CHKiRet(TCPSendBufUncompressed(pTarget, zipBuf, output.pos));
        }
    } while (input.pos != input.size || (op == ZSTD_e_flush && remaining != 0));

finalize_it:
    RETiRet;
#else
    (void)pTarget;
    (void)buf;
    (void)len;
    (void)bIsFlush;
    LogError(0, RS_RET_PARAM_ERROR, "omfwd: zstd stream compression requested but rsyslog was built without libzstd");
    return RS_RET_PARAM_ERROR;
#endif
}

static rsRetVal TCPSendBufCompressed(targetData_t *pTarget, uchar *const buf, unsigned len, sbool bIsFlush) {
    wrkrInstanceData_t *const pWrkrData = (wrkrInstanceData_t *)pTarget->pWrkrData;

    if (pWrkrData->pData->compressionDriver == COMPRESS_DRIVER_ZSTD)
        return TCPSendBufCompressedZstd(pTarget, buf, len, bIsFlush);
    else
        return TCPSendBufCompressedZlib(pTarget, buf, len, bIsFlush);
}

static rsRetVal TCPSendBuf(targetData_t *pTarget, uchar *buf, unsigned len, sbool bIsFlush) {
    wrkrInstanceData_t *pWrkrData = (wrkrInstanceData_t *)pTarget->pWrkrData;
    DEFiRet;
    if (pWrkrData->pData->compressionMode >= COMPRESS_STREAM_ALWAYS)
        iRet = TCPSendBufCompressed(pTarget, buf, len, bIsFlush);
    else
        iRet = TCPSendBufUncompressed(pTarget, buf, len);
    RETiRet;
}

/* finish zlib buffer, to be called before closing the ZIP file (if running in stream mode). */
static rsRetVal doZlibFinish(targetData_t *pTarget) {
    int zRet; /* zlib return state */
    DEFiRet;
    unsigned outavail;
    uchar zipBuf[32 * 1024];

    if (!pTarget->bzInitDone) goto done;

    // TODO: can we get this into a single common function?
    pTarget->zstrm.avail_in = 0;
    /* run deflate() on buffer until everything has been compressed */
    do {
        DBGPRINTF("in deflate() loop, avail_in %d, total_in %ld\n", pTarget->zstrm.avail_in, pTarget->zstrm.total_in);
        pTarget->zstrm.avail_out = sizeof(zipBuf);
        pTarget->zstrm.next_out = zipBuf;
        zRet = deflate(&pTarget->zstrm, Z_FINISH); /* no bad return value */
        DBGPRINTF("after deflate, ret %d, avail_out %d\n", zRet, pTarget->zstrm.avail_out);
        outavail = sizeof(zipBuf) - pTarget->zstrm.avail_out;
        if (outavail != 0) {
            CHKiRet(TCPSendBufUncompressed(pTarget, zipBuf, outavail));
        }
    } while (pTarget->zstrm.avail_out == 0);

finalize_it:
    zRet = deflateEnd(&pTarget->zstrm);
    if (zRet != Z_OK) {
        DBGPRINTF("error %d returned from zlib/deflateEnd()\n", zRet);
    }

    pTarget->bzInitDone = 0;
done:
    RETiRet;
}

static rsRetVal doZstdFinish(targetData_t *pTarget) {
#ifdef ENABLE_LIBZSTD
    DEFiRet;
    uchar zipBuf[32 * 1024];

    if (!pTarget->bzInitDone) goto done;

    ZSTD_inBuffer input = {zipBuf, 0, 0};
    size_t remaining;
    do {
        ZSTD_outBuffer output = {zipBuf, sizeof(zipBuf), 0};
        remaining = ZSTD_compressStream2(pTarget->zstdCctx, &output, &input, ZSTD_e_end);
        if (ZSTD_isError(remaining)) {
            LogError(0, RS_RET_ZLIB_ERR, "omfwd: error finishing zstd stream: %s", ZSTD_getErrorName(remaining));
            ABORT_FINALIZE(RS_RET_ZLIB_ERR);
        }
        if (output.pos != 0) {
            CHKiRet(TCPSendBufUncompressed(pTarget, zipBuf, output.pos));
        }
    } while (remaining != 0);

finalize_it:
    if (pTarget->zstdCctx != NULL) {
        const size_t zRet = ZSTD_freeCCtx(pTarget->zstdCctx);
        if (ZSTD_isError(zRet)) {
            LogError(0, RS_RET_ZLIB_ERR, "omfwd: error from ZSTD_freeCCtx(): %s", ZSTD_getErrorName(zRet));
        }
        pTarget->zstdCctx = NULL;
    }
    pTarget->bzInitDone = 0;
done:
    RETiRet;
#else
    (void)pTarget;
    return RS_RET_OK;
#endif
}

static rsRetVal doCompressionFinish(targetData_t *pTarget) {
    if (pTarget->pData->compressionDriver == COMPRESS_DRIVER_ZSTD)
        return doZstdFinish(pTarget);
    else
        return doZlibFinish(pTarget);
}


/* Add frame to send buffer (or send, if requried)
 */
static rsRetVal TCPSendFrame(void *pvData, char *msg, const size_t len) {
    DEFiRet;
    targetData_t *pTarget = (targetData_t *)pvData;

    DBGPRINTF("omfwd: add %zu bytes to send buffer (curr offs %u, max len %d) msg: %*s\n", len, pTarget->offsSndBuf,
              pTarget->maxLenSndBuf, (int)len, msg);
    if (pTarget->oversize_owed_len != 0 &&
        (len != pTarget->oversize_owed_len || memcmp(pTarget->oversize_buf, msg, len) != 0)) {
        /* A deferred write on oversize_buf must be repeated with the same
         * bytes. A different frame (tcpclt resending its previous message
         * after a reconnect, for one) can neither complete it nor reuse the
         * buffer, so the connection is dropped. */
        LogMsg(0, RS_RET_SUSPENDED, LOG_WARNING,
               "omfwd: target %s:%s owes a deferred write that the next send does not repeat, "
               "dropping the connection",
               pTarget->target_name, pTarget->port);
        DestructTargetData(pTarget, 0);
        ABORT_FINALIZE(RS_RET_SUSPENDED);
    }
    if (pTarget->offsSndBuf != 0 && (pTarget->offsSndBuf + len) >= (size_t)pTarget->maxLenSndBuf) {
        /* no buffer space left, need to commit previous records. With the
         * current API, there unfortunately is no way to signal this
         * state transition to the upper layer.
         */
        DBGPRINTF(
            "omfwd: we need to do a tcp send due to buffer "
            "out of space. If the transaction fails, this will "
            "lead to duplication of messages");
        CHKiRet(TCPSendBuf(pTarget, pTarget->sndBuf, pTarget->offsSndBuf, NO_FLUSH));
        pTarget->offsSndBuf = 0;
        pTarget->offs_snd_buf_tx_start = 0;
        pTarget->hash_write_pending = 0;
    }

    /* check if the message is too large to fit into buffer */
    if (len > sizeof(pTarget->sndBuf)) {
        uchar *frame = (uchar *)msg;
        if (pTarget->pData->pool_policy == POOL_HASH) {
            /* An owed write was checked above to be this frame, already in
             * the buffer. Otherwise nothing is owed and the buffer may grow. */
            if (pTarget->oversize_owed_len == 0) {
                if (pTarget->oversize_buf_size < len) {
                    free(pTarget->oversize_buf);
                    pTarget->oversize_buf_size = 0;
                    CHKmalloc(pTarget->oversize_buf = malloc(len));
                    pTarget->oversize_buf_size = len;
                }
                memcpy(pTarget->oversize_buf, msg, len);
            }
            frame = pTarget->oversize_buf;
        }
        iRet = TCPSendBuf(pTarget, frame, len, NO_FLUSH);
        if (frame == pTarget->oversize_buf) pTarget->oversize_owed_len = (iRet == RS_RET_RETRY) ? len : 0;
        CHKiRet(iRet);
        pTarget->hash_write_pending = 0;
        ABORT_FINALIZE(RS_RET_OK); /* committed everything so far */
    }

    /* we now know the buffer has enough free space */
    memcpy(pTarget->sndBuf + pTarget->offsSndBuf, msg, len);
    pTarget->offsSndBuf += len;
    iRet = RS_RET_DEFER_COMMIT;

finalize_it:
    RETiRet;
}


/**
 * @brief Initialize one worker-local TCP or TLS target connection.
 * @param pTarget Worker-owned target state to initialize and connect.
 * @return RS_RET_OK on success or an rsRetVal stream, driver, or connection error.
 * @details Constructs the selected stream driver, applies immutable action
 *        settings, and passes namespace and source policy through Connect2().
 *        Partial transport state is destroyed on failure.
 */
static rsRetVal TCPSendInitTarget(targetData_t *const pTarget) {
    DEFiRet;
    wrkrInstanceData_t *const pWrkrData = (wrkrInstanceData_t *)pTarget->pWrkrData;
    instanceData *pData = pWrkrData->pData;


    // TODO-RG: check error case - we need to make sure that we handle the situation correctly
    //	    when SOME calls fails - else we may get into big trouble during de-init
    if (pTarget->pNetstrm == NULL) {
        dbgprintf("TCPSendInitTarget CREATE %s:%s, conn %d\n", pTarget->target_name, pTarget->port,
                  pTarget->bIsConnected);
        CHKiRet(netstrms.Construct(&pTarget->pNS));
        /* the stream driver must be set before the object is finalized! */
        CHKiRet(netstrms.SetDrvrName(pTarget->pNS, pData->pszStrmDrvr));
        CHKiRet(netstrms.ConstructFinalize(pTarget->pNS));

        /* now create the actual stream and connect to the server */
        CHKiRet(netstrms.CreateStrm(pTarget->pNS, &pTarget->pNetstrm));
        CHKiRet(netstrm.ConstructFinalize(pTarget->pNetstrm));
        CHKiRet(netstrm.SetDrvrMode(pTarget->pNetstrm, pData->iStrmDrvrMode));
        CHKiRet(netstrm.SetDrvrCheckExtendedKeyUsage(pTarget->pNetstrm, pData->iStrmDrvrExtendedCertCheck));
        CHKiRet(netstrm.SetDrvrPrioritizeSAN(pTarget->pNetstrm, pData->iStrmDrvrSANPreference));
        CHKiRet(netstrm.SetDrvrTlsVerifyDepth(pTarget->pNetstrm, pData->iStrmTlsVerifyDepth));
        /* now set optional params, but only if they were actually configured */
        if (pData->pszStrmDrvrAuthMode != NULL) {
            CHKiRet(netstrm.SetDrvrAuthMode(pTarget->pNetstrm, pData->pszStrmDrvrAuthMode));
        }
        /* Call SetDrvrPermitExpiredCerts required
         * when param is NULL default handling for ExpiredCerts is set! */
        CHKiRet(netstrm.SetDrvrPermitExpiredCerts(pTarget->pNetstrm, pData->pszStrmDrvrPermitExpiredCerts));
        CHKiRet(netstrm.SetDrvrTlsCAFile(pTarget->pNetstrm, pData->pszStrmDrvrCAFile));
        CHKiRet(netstrm.SetDrvrTlsCRLFile(pTarget->pNetstrm, pData->pszStrmDrvrCRLFile));
        CHKiRet(netstrm.SetDrvrTlsCAExtraFiles(pTarget->pNetstrm, pData->pszStrmDrvrCAExtraFiles));
        CHKiRet(netstrm.SetDrvrTlsKeyFile(pTarget->pNetstrm, pData->pszStrmDrvrKeyFile));
        CHKiRet(netstrm.SetDrvrTlsCertFile(pTarget->pNetstrm, pData->pszStrmDrvrCertFile));

        if (pData->pszStrmDrvrRemoteSNI != NULL) {
            CHKiRet(netstrm.SetDrvrRemoteSNI(pTarget->pNetstrm, pData->pszStrmDrvrRemoteSNI));
        }

        if (pData->pPermPeers != NULL) {
            CHKiRet(netstrm.SetDrvrPermPeers(pTarget->pNetstrm, pData->pPermPeers));
        }
        /* params set, now connect */
        if (pData->gnutlsPriorityString != NULL) {
            CHKiRet(netstrm.SetGnutlsPriorityString(pTarget->pNetstrm, pData->gnutlsPriorityString));
        }
        CHKiRet(netstrm.SetTcpUserTimeout(pTarget->pNetstrm, pData->tcp_user_timeout_ms));
        const nsd_connect_params_t connectParams = {NSD_CONNECT_PARAMS_VERSION,
                                                    glbl.GetDefPFFamily(runModConf->pConf),
                                                    (uchar *)pTarget->port,
                                                    (uchar *)pTarget->target_name,
                                                    pData->device,
                                                    pData->network_namespace,
                                                    pData->source_policy,
                                                    pData->ipfreebind};
        CHKiRet(netstrm.Connect2(pTarget->pNetstrm, &connectParams));

        ATOMIC_INC_uint64(&pTarget->pTargetStats->numConnects, &pTarget->pTargetStats->mut_numConnects);

        /* set keep-alive if enabled */
        if (pData->bKeepAlive) {
            CHKiRet(netstrm.SetKeepAliveProbes(pTarget->pNetstrm, pData->iKeepAliveProbes));
            CHKiRet(netstrm.SetKeepAliveIntvl(pTarget->pNetstrm, pData->iKeepAliveIntvl));
            CHKiRet(netstrm.SetKeepAliveTime(pTarget->pNetstrm, pData->iKeepAliveTime));
            CHKiRet(netstrm.EnableKeepAlive(pTarget->pNetstrm));
        }

        LogMsg(0, RS_RET_DEBUG, LOG_DEBUG, "omfwd: [wrkr %u] TCPSendInitTarget established connection to %s:%s",
               pTarget->pWrkrData->wrkrID, pTarget->target_name, pTarget->port);
    }

finalize_it:
    if (iRet != RS_RET_OK) {
        dbgprintf("TCPSendInitTarget FAILED with %d.\n", iRet);
        DestructTargetData(pTarget, 0);
    }

    RETiRet;
}


/* Callback to initialize the provided target.
 * rgerhards, 2007-12-28
 */
static rsRetVal TCPSendInit(void *pvData) {
    return TCPSendInitTarget((targetData_t *)pvData);
}

/* This callback function is called immediately before a send retry is attempted.
 * It shall clean up whatever makes sense.
 * side-note: TCPSendInit() is called afterwards by the generic tcp client code.
 */
static rsRetVal TCPSendPrepRetry(void *pvData) {
    DestructTargetData((targetData_t *)pvData, 0);
    /* Even if the destruct fails, it does not help to provide this info to
     * the upper layer. Also, DestructTargetData() does currently not
     * provide a return status.
     */
    return RS_RET_OK;
}

/* count the actual number of active targets.
 */
static int worker_active_targets(const wrkrInstanceData_t *const pWrkrData) {
    int activeTargets = 0;
    for (int j = 0; j < pWrkrData->pData->nTargets; ++j) {
        if (pWrkrData->target[j].bIsConnected) {
            activeTargets++;
        }
    }

    return activeTargets;
}

static int countActiveTargets(const wrkrInstanceData_t *const pWrkrData) {
    const int activeTargets = worker_active_targets(pWrkrData);
    /* This shared value is telemetry, never authority over another WID's
     * retry timing or transaction outcome. */
    int oldVal, newVal;
    do {
        oldVal = ATOMIC_LOAD_32BIT_RELAXED(&pWrkrData->pData->nActiveTargets, &pWrkrData->pData->mut_nActiveTargets);
        if (oldVal == activeTargets) {
            break; /* no change, so no log message either */
        }
        newVal = activeTargets;
    } while (!ATOMIC_CAS(&pWrkrData->pData->nActiveTargets, oldVal, newVal, &pWrkrData->pData->mut_nActiveTargets));

    if (oldVal != activeTargets) {
        LogMsg(0, RS_RET_DEBUG, LOG_DEBUG, "omfwd: [wrkr %u] number of active targets changed from %d to %d",
               pWrkrData->wrkrID, oldVal, activeTargets);
    }
    return activeTargets;
}


/* check if the action as while is working (one target is OK) or suspended.
 * Try to resume initially not working targets along the way.
 */
static rsRetVal poolTryResume(wrkrInstanceData_t *const pWrkrData) {
    DEFiRet;
    int oneTargetOK = 0;
    for (int j = 0; j < pWrkrData->pData->nTargets; ++j) {
        if (pWrkrData->target[j].bIsConnected) {
            if (CheckConnection(&(pWrkrData->target[j])) == RS_RET_OK) {
                oneTargetOK = 1;
            }
        } else {
            DBGPRINTF("omfwd: poolTryResume, calling tryResume, target %d\n", j);
            iRet = doTryResume(&(pWrkrData->target[j]));
            DBGPRINTF("omfwd: poolTryResume, done	 tryResume, target %d, iRet %d\n", j, iRet);
            if (iRet == RS_RET_OK) {
                oneTargetOK = 1;
            }
        }
    }
    if (oneTargetOK) {
        iRet = RS_RET_OK;
    }
    DBGPRINTF("poolTryResume: oneTargetOK %d, iRet %d\n", oneTargetOK, iRet);
    RETiRet;
}

static rsRetVal open_udp_sockets(targetData_t *const target) {
    DEFiRet;
    const instanceData *const data = target->pData;
    const sbool bind_source = data->udp_source_name != NULL;
    const char *const name = bind_source ? data->udp_source_name : target->target_name;

    target->pSockArray = net.netns_create_udp_socket((uchar *)name, NULL, 0, bind_source, 0, data->UDPSendBuf,
                                                     data->ipfreebind, data->device, data->network_namespace);
    if (target->pSockArray == NULL) {
        ABORT_FINALIZE(RS_RET_SUSPENDED);
    }
    if (!bind_source) {
        FINALIZE;
    }

    sbool compatible = RSFALSE;
    CHKmalloc(target->pSockFamilies = calloc((size_t)*target->pSockArray, sizeof(*target->pSockFamilies)));
    for (int i = 0; i < *target->pSockArray; ++i) {
        struct sockaddr_storage local;
        socklen_t length = sizeof(local);
        if (getsockname(target->pSockArray[i + 1], (struct sockaddr *)&local, &length) != 0) {
            LogError(errno, RS_RET_SUSPENDED, "omfwd: could not inspect UDP bind socket for '%s'", name);
            ABORT_FINALIZE(RS_RET_SUSPENDED);
        }
        target->pSockFamilies[i] = local.ss_family;
        for (const struct addrinfo *destination = target->f_addr; destination != NULL;
             destination = destination->ai_next) {
            if (destination->ai_family == local.ss_family) {
                compatible = RSTRUE;
                break;
            }
        }
    }
    if (!compatible) {
        LogError(0, RS_RET_SUSPENDED, "omfwd: no UDP target address for host '%s' matches bind address '%s'",
                 target->target_name, name);
        ABORT_FINALIZE(RS_RET_SUSPENDED);
    }

finalize_it:
    RETiRet;
}

/* try to resume connection if it is not ready
 * When done, we set the time of earliest resumption. This is to handle
 * suspend and resume within the target connection pool.
 * rgerhards, 2007-08-02
 */
static rsRetVal doTryResume(targetData_t *pTarget) {
    wrkrInstanceData_t *const pWrkrData = (wrkrInstanceData_t *)pTarget->pWrkrData;
    instanceData *const pData = pWrkrData->pData;
    int iErr;
    struct addrinfo *res = NULL;
    struct addrinfo hints;
    DEFiRet;

    const int nActiveTargets = worker_active_targets(pTarget->pWrkrData);

    DBGPRINTF("doTryResume: isConnected: %d, ttResume %lld, LastActiveTargets: %d\n", pTarget->bIsConnected,
              (long long)pTarget->ttResume, nActiveTargets);

    if (pTarget->bIsConnected) FINALIZE;

    /* we look at the resume counter only if we have active targets at all - otherwise
     * rsyslog core handles the retry timing.
     */
    if (pTarget->ttResume > 0 && nActiveTargets > 0) {
        time_t ttNow;
        datetime.GetTime(&ttNow);
        if (ttNow < pTarget->ttResume) {
            DBGPRINTF("omfwd: doTryResume: %s not yet time to retry, time %lld, ttResume %lld\n", pTarget->target_name,
                      (long long)ttNow, (long long)pTarget->ttResume);
            ABORT_FINALIZE(RS_RET_SUSPENDED);
        }
    }

    /* The remote address is not yet known and needs to be obtained */
    if (pData->protocol == FORW_UDP) {
        memset(&hints, 0, sizeof(hints));
        /* port must be numeric, because config file syntax requires this */
        hints.ai_flags = AI_NUMERICSERV;
        hints.ai_family = glbl.GetDefPFFamily(runModConf->pConf);
        hints.ai_socktype = SOCK_DGRAM;
        if ((iErr = (net.netns_getaddrinfo(pTarget->target_name, pTarget->port, &hints, &res,
                                           pData->network_namespace))) != 0) {
            LogError(0, RS_RET_SUSPENDED, "omfwd: could not get addrinfo for hostname '%s':'%s': %s",
                     pTarget->target_name, pTarget->port, net.netns_gai_strerror(iErr));
            ABORT_FINALIZE(RS_RET_SUSPENDED);
        }
        if (pData->source_policy != NULL) {
            const struct addrinfo *destination;
            for (destination = res; destination != NULL; destination = destination->ai_next) {
                if (net.source_policy_select(pData->source_policy, destination->ai_addr, NULL) != NULL) {
                    break;
                }
            }
            if (destination == NULL) {
                LogError(0, RS_RET_SUSPENDED, "omfwd: no configured source address matches a destination family");
                ABORT_FINALIZE(RS_RET_SUSPENDED);
            }
        }
        DBGPRINTF("%s found, resuming.\n", pTarget->target_name);
        pTarget->f_addr = res;
        res = NULL;
        if (pData->source_policy == NULL) {
            CHKiRet(open_udp_sockets(pTarget));
        }
    } else {
        CHKiRet(TCPSendInitTarget((void *)pTarget));
    }
    pTarget->bIsConnected = 1;

finalize_it:
    if (res != NULL) {
        net.netns_freeaddrinfo(res);
    }
    if (iRet != RS_RET_OK) {
        if (pData->protocol == FORW_UDP) {
            DestructTargetData(pTarget, 0);
        }
        iRet = RS_RET_SUSPENDED;
    }

    RETiRet;
}


BEGINtryResume
    CODESTARTtryResume;
    iRet = poolTryResume(pWrkrData);
    /* Another worker can replace the shared telemetry immediately. Only this
     * worker's connections determine whether its transaction must retry. */
    const int nActiveTargets = countActiveTargets(pWrkrData);

    LogMsg(0, RS_RET_DEBUG, LOG_DEBUG,
           "omfwd: [wrkr %u/%" PRIuPTR
           "] tryResume was called by rsyslog core: "
           "active targets: %d, overall return state %d",
           pWrkrData->wrkrID, (uintptr_t)pthread_self(), nActiveTargets, iRet);
ENDtryResume


BEGINbeginTransaction
    CODESTARTbeginTransaction;
    dbgprintf("omfwd: beginTransaction\n");
    /* note: we need to try resume so that we are at least at the start
     * of the transaction aware of target states. It is not useful to
     * start a transaction when we know it will most probably fail.
     */
    iRet = poolTryResume(pWrkrData);

    if (iRet == RS_RET_SUSPENDED) {
        LogMsg(0, RS_RET_SUSPENDED, LOG_WARNING,
               "omfwd: [wrkr %d/%" PRIuPTR
               "] no working target servers in "
               "pool available, suspending action (state: beginTx)",
               pWrkrData->wrkrID, (uintptr_t)pthread_self());
    }
ENDbeginTransaction


/* djb2 string hash + a fixed avalanche finalizer, for pool.policy="hash" target
 * selection. Dependency-free so omfwd needs no extra include; deterministic
 * across restarts and across mesh nodes for a given key (no per-instance seed).
 *
 * djb2's multiplier (33) is congruent to 1 modulo every power of two up to 32,
 * so for the realistic pool sizes (2/4/8 targets) "h % nTargets" on the raw
 * accumulator would reduce to a plain byte-sum checksum of the key: any
 * anagram or byte-permutation collides, and an attacker can steer a message to
 * a chosen target by adjusting a single byte. The murmur3 fmix32 finalizer
 * below mixes every input bit into the low bits before the caller reduces mod
 * nTargets, without reintroducing a seed (which would break the cross-node
 * determinism the feature exists for). */
#if defined(__clang__)
    #pragma GCC diagnostic ignored "-Wunknown-attributes"
#endif
static unsigned
#if defined(__clang__)
    __attribute__((no_sanitize("unsigned-integer-overflow")))
#endif
    omfwd_hash_key(const uchar *key, const size_t len) {
    unsigned h = 5381;
    if (key != NULL) {
        /* the rendered length, so an embedded NUL does not cut the key short */
        for (size_t i = 0; i < len; ++i) h = ((h << 5) + h) + key[i]; /* h * 33 + c */
    }
    h ^= h >> 16;
    h *= 0x85ebca6bu;
    h ^= h >> 13;
    h *= 0xc2b2ae35u;
    h ^= h >> 16;
    return h;
}


static rsRetVal processMsg(targetData_t *__restrict__ const pTarget, actWrkrIParams_t *__restrict__ const iparam) {
    wrkrInstanceData_t *const pWrkrData = (wrkrInstanceData_t *)pTarget->pWrkrData;
    uchar *psz; /* temporary buffering */
    register unsigned l;
    int iMaxLine;
    Bytef *out = NULL; /* for compression */
    instanceData *__restrict__ const pData = pWrkrData->pData;
    DEFiRet;

    iMaxLine = glbl.GetMaxLine(runModConf->pConf);

    psz = iparam->param;
    l = iparam->lenStr;
    if ((int)l > iMaxLine) l = iMaxLine;

    /* Check if we should compress and, if so, do it. We also
     * check if the message is large enough to justify compression.
     * The smaller the message, the less likely is a gain in compression.
     * To save CPU cycles, we do not try to compress very small messages.
     * What "very small" means needs to be configured. Currently, it is
     * hard-coded but this may be changed to a config parameter.
     * rgerhards, 2006-11-30
     */
    if (pData->compressionMode == COMPRESS_SINGLE_MSG && (l > CONF_MIN_SIZE_FOR_COMPRESS)) {
        uLongf destLen = iMaxLine + iMaxLine / 100 + 12; /* recommended value from zlib doc */
        uLong srcLen = l;
        int ret;
        CHKmalloc(out = (Bytef *)malloc(destLen));
        out[0] = 'z';
        out[1] = '\0';
        ret = compress2((Bytef *)out + 1, &destLen, (Bytef *)psz, srcLen, pData->compressionLevel);
        dbgprintf("Compressing message, length was %d now %d, return state  %d.\n", l, (int)destLen, ret);
        if (ret != Z_OK) {
            /* if we fail, we complain, but only in debug mode
             * Otherwise, we are silent. In any case, we ignore the
             * failed compression and just sent the uncompressed
             * data, which is still valid. So this is probably the
             * best course of action.
             * rgerhards, 2006-11-30
             */
            dbgprintf("Compression failed, sending uncompressed message\n");
        } else if (destLen + 1 < l) {
            /* only use compression if there is a gain in using it! */
            dbgprintf("there is gain in compression, so we do it\n");
            psz = out;
            l = destLen + 1; /* take care for the "z" at message start! */
        }
        ++destLen;
    }

    if (pData->protocol == FORW_UDP) {
        /* forward via UDP */
        CHKiRet(UDPSend(pWrkrData, psz, l));  // TODO-RG: always add "actualTarget"!
    } else {
        /* forward via TCP */
        iRet = tcpclt.Send(pTarget->pTCPClt, pTarget, (char *)psz, l);
        if (iRet == RS_RET_RETRY) {
            DBGPRINTF("omfwd: TCP send deferred for retry to %s:%s\n", pTarget->target_name, pTarget->port);
        } else if (iRet != RS_RET_OK && iRet != RS_RET_DEFER_COMMIT && iRet != RS_RET_PREVIOUS_COMMITTED) {
            /* error! */
            LogError(0, iRet, "omfwd: error forwarding via tcp to %s:%s, suspending target", pTarget->target_name,
                     pTarget->port);
            DestructTargetData(pTarget, 0);
            iRet = RS_RET_SUSPENDED;
        }
    }

finalize_it:
    if (iRet == RS_RET_OK || iRet == RS_RET_DEFER_COMMIT || iRet == RS_RET_PREVIOUS_COMMITTED) {
        ATOMIC_INC_uint64(&pTarget->pTargetStats->sentMsgs, &pTarget->pTargetStats->mut_sentMsgs);
    }

    free(out); /* is NULL if it was never used... */
    RETiRet;
}

/* pool.policy="hash" deferred send (RS_RET_RETRY: TLS waits for a read
 * before it can write). The send is repeated in place, with the same buffer
 * and length, as OpenSSL and GnuTLS require of a retried write. Suspending
 * right away would make the action engine replay the whole batch: frames
 * still in a send buffer would go out twice, messages of one key could be
 * reordered, and the ratelimiter would count them again. The wait is
 * bounded per commitTransaction, across all targets and messages, like the
 * engine's own local retry of one second. */
#define HASH_RETRY_ATTEMPTS 100
#define HASH_RETRY_SLEEP_USEC 10000

/* After the bounded wait the action is suspended and the engine replays the
 * batch, so the frames this transaction queued are dropped, except on a
 * target whose write became pending in this transaction: it owes the whole
 * buffer, which must be offered again with at least the same bytes. A write
 * owed from an earlier transaction lies within offs_snd_buf_tx_start, so
 * that target is rolled back like the others. Bytes queued by earlier
 * transactions stay. Data the kernel already accepted (other targets'
 * flushed share of the batch included) and the share of a target that
 * became pending here can be delivered twice. */
static void snd_buf_rollback_tx(wrkrInstanceData_t *const pWrkrData) {
    for (int j = 0; j < pWrkrData->pData->nTargets; ++j) {
        targetData_t *const pTarget = &pWrkrData->target[j];
        if (pTarget->hash_write_pending && pTarget->hash_write_pending_tx) continue;
        if (pTarget->offsSndBuf > pTarget->offs_snd_buf_tx_start) pTarget->offsSndBuf = pTarget->offs_snd_buf_tx_start;
    }
}

BEGINcommitTransaction
    unsigned i;
    int nActiveTargets;
    char namebuf[264]; /* 256 for FQDN, 5 for port and 3 for transport => 264 */
    sbool bFlushRetry = 0;
    /* pool.policy="hash": a connected target returned RS_RET_RETRY. Do not
     * probe another slot. Mapped to RS_RET_SUSPENDED below, because the
     * action engine treats a raw RS_RET_RETRY from commitTransaction as a
     * permanent data failure and drops the batch. */
    sbool hash_send_retry = 0;
    int hash_retry_budget = HASH_RETRY_ATTEMPTS; /* sleeps left for this commit */
    CODESTARTcommitTransaction;
    for (int j = 0; j < pWrkrData->pData->nTargets; ++j) {
        pWrkrData->target[j].offs_snd_buf_tx_start = pWrkrData->target[j].offsSndBuf;
        pWrkrData->target[j].hash_write_pending_tx = 0;
    }
    /* if needed, rebind first. This ensure we can deliver to the rebound addresses.
     * Note that rebind requires reconnect (TCP) or socket recreation (UDP) to
     * the new targets. DestructInstanceData() drops the transport state and
     * poolTryResume() creates the next connection. The per-worker tcpclt
     * objects stay valid across rebinds and must not be reallocated here.
     */
    if (pWrkrData->pData->iRebindInterval && (pWrkrData->nXmit++ >= pWrkrData->pData->iRebindInterval)) {
        dbgprintf("REBIND (sent %d, interval %d) - omfwd dropping target connection (as configured)\n",
                  pWrkrData->nXmit, pWrkrData->pData->iRebindInterval);
        pWrkrData->nXmit = 0; /* else we have an addtl wrap at 2^31-1 */
        DestructInstanceData(pWrkrData, 1);
        LogMsg(0, RS_RET_PARAM_ERROR, LOG_WARNING, "omfwd: dropped connections due to configured rebind interval");
    }

    CHKiRet(poolTryResume(pWrkrData));
    countActiveTargets(pWrkrData);

    DBGPRINTF("pool %s:%s/%s\n", pWrkrData->pData->target_name[0], pWrkrData->pData->ports[0],
              pWrkrData->pData->protocol == FORW_UDP ? "udp" : "tcp");

    /* we use a rate-limiter based on the first pool members name. This looks
     * good enough. As an alternative, we may consider creating a special pool
     * name. But we leave this for when need actually arises.
     */
    if (pWrkrData->pData->ratelimiter) {
        snprintf(namebuf, sizeof namebuf, "%s:[%s]:%s", pWrkrData->pData->protocol == FORW_UDP ? "udp" : "tcp",
                 pWrkrData->pData->target_name[0], pWrkrData->pData->ports[0]);
    }

    for (i = 0; i < nParams; ++i) {
        /* If rate limiting is enabled, check whether this message has to be discarded */
        if (pWrkrData->pData->ratelimiter) {
            iRet = ratelimitMsgCount(pWrkrData->pData->ratelimiter, 0, namebuf);
            if (iRet == RS_RET_DISCARDMSG) {
                iRet = RS_RET_OK;
                continue;
            } else if (iRet != RS_RET_OK) {
                LogError(0, RS_RET_ERR, "omfwd: action '%s' error during rate limit: %d.\n",
                         actionGetName(pWrkrData->pData->pAction), iRet);
            }
        }

        int trynbr = 0;
        int dotry = 1;
        /* pool.policy="hash": route by hash(routing-key) so the same key always
         * lands on the same target. A down target (not connected, or a send
         * that suspended it) linear-probes the pool so failover still works.
         * RS_RET_RETRY is not that case: the target is still connected and the
         * send was only deferred, so the probe stops and the action retries.
         * Default (round-robin) keeps the historical per-worker counter
         * behaviour untouched, including its handling of RS_RET_RETRY. */
        /* Reduced mod nTargets here, once, rather than in the loop below: trynbr
         * is bounded by nTargets, so (hash_base + trynbr) can never overflow
         * unsigned, and the probe sequence can't skip or repeat a slot on wrap. */
        const unsigned hash_base = (pWrkrData->pData->pool_policy == POOL_HASH)
                                       ? omfwd_hash_key(actParam(pParams, pWrkrData->pData->num_tpls, i, 1).param,
                                                        actParam(pParams, pWrkrData->pData->num_tpls, i, 1).lenStr) %
                                             pWrkrData->pData->nTargets
                                       : 0;
        while (dotry && trynbr < pWrkrData->pData->nTargets) {
            /* In the future we may consider if we would like to have targets on
               a per-worker or global basis. We now use worker because otherwise we
               have thread interdependence, which hurts performance. But this
               can lead to uneven distribution of messages when multiple workers run.
             */
            const unsigned actualTarget = (pWrkrData->pData->pool_policy == POOL_HASH)
                                              ? (hash_base + (unsigned)trynbr) % pWrkrData->pData->nTargets
                                              : (pWrkrData->actualTarget++) % pWrkrData->pData->nTargets;
            targetData_t *pTarget = &(pWrkrData->target[actualTarget]);
            DBGPRINTF("load balancer: trying actualTarget %u [%u]: policy %d, try %d, isConnected %d, wrkr %p\n",
                      actualTarget,
                      (pWrkrData->pData->pool_policy == POOL_RR) ? pWrkrData->actualTarget - 1 : actualTarget,
                      pWrkrData->pData->pool_policy, trynbr, pTarget->bIsConnected, pWrkrData);
            if (pTarget->bIsConnected) {
                DBGPRINTF("RGER: sending to actualTarget %d: try %d\n", actualTarget, trynbr);
                iRet = processMsg(pTarget, &actParam(pParams, pWrkrData->pData->num_tpls, i, 0));
                /* A deferred send stays on its target. processMsg is
                 * repeatable: a deferred buffer flush leaves the buffer as
                 * it was and the frame unqueued, so the repeat offers the
                 * same bytes again. */
                /* a target already pending got its wait: suspend at once
                 * instead of waiting again for every replayed message */
                while (pWrkrData->pData->pool_policy == POOL_HASH && iRet == RS_RET_RETRY &&
                       !pTarget->hash_write_pending && hash_retry_budget > 0) {
                    --hash_retry_budget;
                    srSleep(0, HASH_RETRY_SLEEP_USEC);
                    iRet = processMsg(pTarget, &actParam(pParams, pWrkrData->pData->num_tpls, i, 0));
                }
                if (iRet == RS_RET_OK || iRet == RS_RET_DEFER_COMMIT || iRet == RS_RET_PREVIOUS_COMMITTED) {
                    dotry = 0;
                } else if (pWrkrData->pData->pool_policy == POOL_HASH && iRet == RS_RET_RETRY &&
                           pTarget->offsSndBuf == 0) {
                    /* A frame larger than the send buffer is not kept in it,
                     * and the replayed batch may write other frames to this
                     * target first, which would not repeat the owed write.
                     * Treat the target as down: a new session owes nothing,
                     * and the next pool member is probed as for any failed
                     * target. */
                    LogMsg(0, RS_RET_SUSPENDED, LOG_WARNING,
                           "omfwd: [wrkr %u] target %s:%s kept deferring a send larger than the "
                           "send buffer, dropping the connection",
                           pWrkrData->wrkrID, pTarget->target_name, pTarget->port);
                    DestructTargetData(pTarget, 0);
                } else if (pWrkrData->pData->pool_policy == POOL_HASH && iRet == RS_RET_RETRY) {
                    DBGPRINTF(
                        "omfwd: hash target %u send still deferred after the bounded wait, "
                        "not probing another pool member\n",
                        actualTarget);
                    dotry = 0;
                    hash_send_retry = 1;
                    pTarget->hash_write_pending = 1;
                    pTarget->hash_write_pending_tx = 1;
                }
            }
            trynbr++;
        }

        if (hash_send_retry) {
            /* The action engine replays the whole batch: drop what this
             * transaction queued instead of flushing it first. iRet must not
             * stay RS_RET_RETRY: that code is a data-fail once it leaves
             * commitTransaction. */
            snd_buf_rollback_tx(pWrkrData);
            iRet = RS_RET_OK;
            break;
        }
        if (dotry == 1) {
            LogMsg(0, RS_RET_SUSPENDED, LOG_INFO,
                   "omfwd: [wrkr %u] found no working target server when trying to send "
                   "messages (main loop)",
                   pWrkrData->wrkrID);
            ABORT_FINALIZE(RS_RET_SUSPENDED);
        }
        pWrkrData->nXmit++;
    }

    for (int j = 0; j < pWrkrData->pData->nTargets; ++j) {
        if (pWrkrData->target[j].bIsConnected && pWrkrData->target[j].offsSndBuf != 0) {
            iRet = TCPSendBuf(&(pWrkrData->target[j]), pWrkrData->target[j].sndBuf, pWrkrData->target[j].offsSndBuf,
                              IS_FLUSH);
            while (pWrkrData->pData->pool_policy == POOL_HASH && iRet == RS_RET_RETRY &&
                   !pWrkrData->target[j].hash_write_pending && hash_retry_budget > 0) {
                --hash_retry_budget;
                srSleep(0, HASH_RETRY_SLEEP_USEC);
                iRet = TCPSendBuf(&(pWrkrData->target[j]), pWrkrData->target[j].sndBuf, pWrkrData->target[j].offsSndBuf,
                                  IS_FLUSH);
            }
            if (iRet == RS_RET_OK || iRet == RS_RET_DEFER_COMMIT || iRet == RS_RET_PREVIOUS_COMMITTED) {
                pWrkrData->target[j].offsSndBuf = 0;
                pWrkrData->target[j].offs_snd_buf_tx_start = 0;
                pWrkrData->target[j].hash_write_pending = 0;
            } else if (iRet == RS_RET_RETRY) {
                DBGPRINTF("omfwd: TCP buffer flush deferred for retry to %s:%s\n", pWrkrData->target[j].target_name,
                          pWrkrData->target[j].port);
                if (pWrkrData->pData->pool_policy == POOL_HASH) {
                    /* still pending after the bounded wait: the batch is
                     * replayed, so do not flush this transaction's frames to
                     * the other targets; this one keeps its buffer for the
                     * pending write. Suspending is decided by
                     * hash_send_retry, so the pool-down warning stays off */
                    hash_send_retry = 1;
                    pWrkrData->target[j].hash_write_pending = 1;
                    pWrkrData->target[j].hash_write_pending_tx = 1;
                    snd_buf_rollback_tx(pWrkrData);
                } else {
                    bFlushRetry = 1;
                }
                iRet = RS_RET_OK;
            } else {
                LogMsg(0, RS_RET_SUSPENDED, LOG_WARNING,
                       "omfwd: [wrkr %u] target %s:%s became unavailable during buffer flush. "
                       "Remaining messages will be sent when it is online again.",
                       pWrkrData->wrkrID, pWrkrData->target[j].target_name, pWrkrData->target[j].port);
                DestructTargetData(&(pWrkrData->target[j]), 0);
                /* Note: do not return RS_RET_SUSPENDED here. We only return SUSPENDED
                 * when no pool member is left active (see block below after pool stats).
                 * For multi-target pools, other active targets may continue to work
                 * and the remaining buffered data for this target will be flushed once
                 * it resumes on a subsequent transaction.
                 */
                iRet = RS_RET_OK;
            }
        }
    }

finalize_it:
    /*
     * Return semantics for commitTransaction:
     * - Only return RS_RET_SUSPENDED when no pool member is left active.
     *   We use countActiveTargets()'s worker-local return value. When it is
     *   zero, this worker's pool is unavailable and must enter retry logic.
     * - Also return RS_RET_SUSPENDED when a connected target reports
     *   RS_RET_RETRY while flushing its pending TCP buffer. The target remains
     *   connected, but the action engine still needs to schedule another commit
     *   attempt for the retained buffered data.
     * - Also return RS_RET_SUSPENDED when pool.policy="hash" still gets
     *   RS_RET_RETRY from the selected target after the bounded in-place
     *   retry. That target stays selected. Probing the next slot would move
     *   the message to a different shard.
     * - If at least one target remains active and no flush or hash send retry
     *   is pending, we keep returning OK here so that the action is not
     *   suspended at pool level. Any buffered frames for failed targets remain
     *   in that target's send buffer and will be flushed once doTryResume()
     *   re-establishes the connection on a subsequent transaction.
     */
    /* do pool stats */
    nActiveTargets = countActiveTargets(pWrkrData);

    if (bFlushRetry || hash_send_retry || nActiveTargets == 0) {
        /*
         * All pool members are currently unavailable, a connected target
         * needs a retry to finish flushing retained TCP data, or hash
         * selection deferred a send. Return RS_RET_SUSPENDED so the action
         * engine schedules retry handling. Do not return RS_RET_RETRY:
         * handleActionExecResult treats that as a permanent data failure.
         */
        iRet = RS_RET_SUSPENDED;
    }
    if (iRet == RS_RET_SUSPENDED && pWrkrData->pData->pool_policy == POOL_HASH) snd_buf_rollback_tx(pWrkrData);

    if (hash_send_retry) {
        DBGPRINTF(
            "omfwd: [wrkr %u] pool.policy=hash send deferred, staying on that "
            "target and suspending the action for retry\n",
            pWrkrData->wrkrID);
    }
    /* The pool-down warning predates hash send retry. Keep it for every
     * suspend except a pure deferred hash send, where targets are still up
     * and the text would be wrong. */
    if (iRet == RS_RET_SUSPENDED && !(hash_send_retry && !bFlushRetry && nActiveTargets != 0)) {
        LogMsg(0, RS_RET_SUSPENDED, LOG_WARNING,
               "omfwd: [wrkr %d/%" PRIuPTR "] no working target servers in pool available, suspending action",
               pWrkrData->wrkrID, (uintptr_t)pthread_self());
    }
ENDcommitTransaction


/* This function loads TCP support, if not already loaded. It will be called
 * during config processing. To server ressources, TCP support will only
 * be loaded if it actually is used. -- rgerhard, 2008-04-17
 */
static rsRetVal loadTCPSupport(void) {
    DEFiRet;
    CHKiRet(objUse(netstrms, LM_NETSTRMS_FILENAME));
    CHKiRet(objUse(netstrm, LM_NETSTRMS_FILENAME));
    CHKiRet(objUse(tcpclt, LM_TCPCLT_FILENAME));

finalize_it:
    RETiRet;
}


/* initialize TCP structures (if necessary) after the instance has been
 * created.
 */
static rsRetVal initTCP(wrkrInstanceData_t *pWrkrData) {
    instanceData *pData;
    DEFiRet;

    pData = pWrkrData->pData;
    if (pData->protocol == FORW_TCP) {
        for (int i = 0; i < pData->nTargets; ++i) {
            /* create our tcpclt */
            CHKiRet(tcpclt.Construct(&pWrkrData->target[i].pTCPClt));
            CHKiRet(tcpclt.SetResendLastOnRecon(pWrkrData->target[i].pTCPClt, pData->bResendLastOnRecon));
            CHKiRet(tcpclt.SetFraming(pWrkrData->target[i].pTCPClt, pData->tcp_framing));
            CHKiRet(tcpclt.SetFramingDelimiter(pWrkrData->target[i].pTCPClt, pData->tcp_framingDelimiter));
            /* and set callbacks */
            CHKiRet(tcpclt.SetSendInit(pWrkrData->target[i].pTCPClt, TCPSendInit));
            CHKiRet(tcpclt.SetSendFrame(pWrkrData->target[i].pTCPClt, TCPSendFrame));
            CHKiRet(tcpclt.SetSendPrepRetry(pWrkrData->target[i].pTCPClt, TCPSendPrepRetry));
        }
    }
finalize_it:
    RETiRet;
}


static void setInstParamDefaults(instanceData *pData) {
    pData->tplName = NULL;
    pData->pAction = NULL;
    pData->targetSrv = NULL;
    pData->protocol = FORW_UDP;
    pData->network_namespace = NULL;
    pData->source_policy = NULL;
    pData->udp_source_name = NULL;
    pData->tcp_framing = TCP_FRAMING_OCTET_STUFFING;
    pData->tcp_framingDelimiter = '\n';
    pData->pszStrmDrvr = NULL;
    pData->pszStrmDrvrAuthMode = NULL;
    pData->pszStrmDrvrPermitExpiredCerts = NULL;
    pData->pszStrmDrvrRemoteSNI = NULL;
    pData->iStrmDrvrMode = 0;
    pData->bStrmDrvrModeSet = 0;
    pData->iStrmDrvrExtendedCertCheck = 0;
    pData->iStrmDrvrSANPreference = 0;
    pData->iStrmTlsVerifyDepth = 0;
    pData->pszStrmDrvrCAFile = NULL;
    pData->pszStrmDrvrCRLFile = NULL;
    pData->pszStrmDrvrCAExtraFiles = NULL;
    pData->pszStrmDrvrKeyFile = NULL;
    pData->pszStrmDrvrCertFile = NULL;
    pData->iRebindInterval = 0;
    pData->bKeepAlive = 0;
    pData->iKeepAliveProbes = 0;
    pData->iKeepAliveIntvl = 0;
    pData->iKeepAliveTime = 0;
    pData->tcp_user_timeout_ms = 0;
    pData->iConErrSkip = 0;
    pData->gnutlsPriorityString = NULL;
    pData->bResendLastOnRecon = 0;
    pData->bExtendedConnCheck = 1; /* traditionally enabled! */
    pData->bSendToAll = -1; /* unspecified */
    pData->iUDPSendDelay = 0;
    pData->UDPSendBuf = 0;
    pData->pPermPeers = NULL;
    pData->compressionLevel = 9;
    pData->compressionDriver = COMPRESS_DRIVER_ZLIB;
    pData->strmCompFlushOnTxEnd = 1;
    pData->compressionMode = COMPRESS_NEVER;
    pData->ipfreebind = IPFREEBIND_ENABLED_WITH_LOG;
    pData->poolResumeInterval = 30;
    pData->ratelimiter = NULL;
    pData->ratelimitInterval = -1;
    pData->ratelimitBurst = -1;
    pData->pszRatelimitName = NULL;
}

/**
 * @brief Convert an omfwd Address configuration array into a source policy.
 * @param pData Action instance that takes ownership of the constructed policy.
 * @param array Borrowed configuration array; scalar Address values have already
 *        been normalized to one element by nvlstGetParams().
 * @return RS_RET_OK on success or an rsRetVal conversion, parse, or allocation error.
 * @details Temporary C strings are always freed before return. An empty array
 *        leaves the action policy NULL and therefore retains OS source selection.
 */
static rsRetVal construct_source_policy(instanceData *const pData, const struct cnfarray *const array) {
    char **specs = NULL;
    size_t converted = 0;
    DEFiRet;

    if (array->nmemb == 0) {
        CHKiRet(net.source_policy_construct(&pData->source_policy, NULL, 0));
        FINALIZE;
    }
    CHKmalloc(specs = calloc((size_t)array->nmemb, sizeof(*specs)));
    for (; converted < (size_t)array->nmemb; ++converted) {
        CHKmalloc(specs[converted] = (char *)es_str2cstr(array->arr[converted], NULL));
    }
    iRet = net.source_policy_construct(&pData->source_policy, (const char *const *)specs, converted);
    if (iRet == RS_RET_INVALID_IP && converted == 1 && *specs[0] != '\0' && strpbrk(specs[0], "/[] \t\r\n") == NULL) {
        /* A single UDP Address used to allow any address understood by the resolver. */
        pData->udp_source_name = specs[0];
        specs[0] = NULL;
        iRet = RS_RET_OK;
    }
    if (iRet != RS_RET_OK) {
        parser_errmsg("omfwd: invalid source address in address parameter");
    }

finalize_it:
    if (specs != NULL) {
        for (size_t index = 0; index < converted; ++index) {
            free(specs[index]);
        }
    }
    free(specs);
    RETiRet;
}

/* support statistics gathering - note: counter names are the same as for
 * previous non-pool based code. This permits easy migration in our opinion.
 */
static rsRetVal setupInstStatsCtrs(instanceData *const pData) {
    uchar ctrName[512];
    DEFiRet;

    if (pData->target_name == NULL) {
        /* This is primarily introduced to keep the static analyzer happy. We
         * do not understand how this situation could actually happen.
         */
        LogError(0, RS_RET_INTERNAL_ERROR,
                 "internal error: target_name is NULL in setupInstStatsCtrs() -"
                 "statistics countes are disable. Report this error to the "
                 "rsyslog project please.");
        ABORT_FINALIZE(RS_RET_INTERNAL_ERROR);
    }

    CHKmalloc(pData->target_stats = (targetStats_t *)calloc(pData->nTargets, sizeof(targetStats_t)));

    for (int i = 0; i < pData->nTargets; ++i) {
        /* if insufficient ports are configured, we use ports[0] for the * missing ports.  */
        snprintf((char *)ctrName, sizeof(ctrName), "%s-%s-%s", (pData->protocol == FORW_TCP) ? "TCP" : "UDP",
                 pData->target_name[i], pData->ports[(i < pData->nPorts) ? i : 0]);
        ctrName[sizeof(ctrName) - 1] = '\0'; /* be on the save side */
        CHKiRet(statsobj.Construct(&(pData->target_stats[i].stats)));
        CHKiRet(statsobj.SetName(pData->target_stats[i].stats, ctrName));
        CHKiRet(statsobj.SetOrigin(pData->target_stats[i].stats, (uchar *)"omfwd"));

        pData->target_stats[i].sentBytes = 0;
        INIT_ATOMIC_HELPER_MUT64(pData->target_stats[i].mut_sentBytes);
        CHKiRet(statsobj.AddCounter(pData->target_stats[i].stats, UCHAR_CONSTANT("bytes.sent"), ctrType_IntCtr,
                                    CTR_FLAG_RESETTABLE, &(pData->target_stats[i].sentBytes)));

        pData->target_stats[i].sentMsgs = 0;
        INIT_ATOMIC_HELPER_MUT64(pData->target_stats[i].mut_sentMsgs);
        CHKiRet(statsobj.AddCounter(pData->target_stats[i].stats, UCHAR_CONSTANT("messages.sent"), ctrType_IntCtr,
                                    CTR_FLAG_RESETTABLE, &(pData->target_stats[i].sentMsgs)));


        pData->target_stats[i].numConnects = 0;
        INIT_ATOMIC_HELPER_MUT64(pData->target_stats[i].mut_numConnects);
        CHKiRet(statsobj.AddCounter(pData->target_stats[i].stats, UCHAR_CONSTANT("num.connects"), ctrType_IntCtr,
                                    CTR_FLAG_RESETTABLE, &(pData->target_stats[i].numConnects)));

        CHKiRet(statsobj.ConstructFinalize(pData->target_stats[i].stats));
    }

finalize_it:
    RETiRet;
}

/** Warn in secure warn mode when omfwd is configured without TLS transport protection. */
static void warnIfNonTlsForwardingConfigured(const instanceData *const pData) {
    if (pData->protocol == FORW_UDP) {
        glblWarnIfInsecureDefault(loadModConf->pConf,
                                  "omfwd action uses protocol=\"udp\" (without TLS); "
                                  "see https://docs.rsyslog.com/doc/faq/tls_mode0_disables_tls.html");
    } else if (pData->protocol == FORW_TCP && pData->iStrmDrvrMode == 0) {
        const uchar *const effectiveDrvr = glblGetEffectiveNetstrmDrvr(loadModConf->pConf, pData->pszStrmDrvr);
        const int tlsHintsConfigured =
            (pData->pszStrmDrvrAuthMode != NULL) || glblIsTlsCapableNetstrmDrvr(effectiveDrvr);
        if (tlsHintsConfigured) {
            glblWarnIfInsecureDefault(loadModConf->pConf,
                                      "omfwd has TLS-related settings but streamdriver.mode=\"0\"; mode 0 uses plain "
                                      "TCP so TLS is not active "
                                      "(see https://docs.rsyslog.com/doc/faq/tls_mode0_disables_tls.html)");
        } else {
            glblWarnIfInsecureDefault(
                loadModConf->pConf,
                "omfwd action uses protocol=\"tcp\" with streamdriver.mode=\"0\" "
                "(plain TCP without TLS); see https://docs.rsyslog.com/doc/faq/tls_mode0_disables_tls.html");
        }
    }

    if (pData->protocol == FORW_TCP && pData->iStrmDrvrMode != 0 && pData->pszStrmDrvrAuthMode != NULL &&
        strcasecmp((const char *)pData->pszStrmDrvrAuthMode, "anon") == 0) {
        glblWarnIfInsecureDefault(
            loadModConf->pConf,
            "omfwd uses streamdriver.authmode=\"anon\"; server identity is not authenticated, so MITM is possible "
            "(see https://docs.rsyslog.com/doc/faq/tls_anon_auth_mitm.html)");
    }
}

static rsRetVal applySecureDefaultsToForwarding(instanceData *const pData) {
    DEFiRet;

    if (pData->protocol == FORW_TCP) {
        const uchar *const effectiveDrvr = glblGetEffectiveNetstrmDrvr(loadModConf->pConf, pData->pszStrmDrvr);
        if (glblIsTlsCapableNetstrmDrvr(effectiveDrvr) && pData->iStrmDrvrMode == 0 &&
            loadModConf->pConf->globals.compatDefaultsSecure == COMPAT_DEFAULTS_SECURE_STRICT) {
            if (pData->bStrmDrvrModeSet) {
                LogError(0, RS_RET_PARAM_ERROR,
                         "omfwd: compatibility.defaults.secure=\"strict\" rejects explicit "
                         "streamdriver.mode=\"0\" with TLS-capable stream driver \"%s\"; use "
                         "streamdriver.mode=\"1\" to enable TLS or select ptcp/plain TCP intentionally",
                         (const char *)effectiveDrvr);
                ABORT_FINALIZE(RS_RET_PARAM_ERROR);
            }
            pData->iStrmDrvrMode = 1;
        }
    }

finalize_it:
    RETiRet;
}

static rsRetVal setLegacyStrmDrvrMode(void __attribute__((unused)) * pVal, int mode) {
    cs.iStrmDrvrMode = mode;
    cs.bStrmDrvrModeSet = 1;
    return RS_RET_OK;
}

static rsRetVal validateTargetSrvTlsAuth(const instanceData *const pData) {
    DEFiRet;

    if (pData->targetSrv == NULL || pData->protocol != FORW_TCP || pData->iStrmDrvrMode == 0) {
        FINALIZE;
    }

    if (pData->pPermPeers != NULL) {
        FINALIZE;
    }

    if (pData->pszStrmDrvrAuthMode == NULL || !strcasecmp((const char *)pData->pszStrmDrvrAuthMode, "x509/name")) {
        LogError(0, RS_RET_PARAM_ERROR,
                 "omfwd: targetSrv with TLS requires streamdriverpermittedpeers when using streamdriverauthmode "
                 "\"x509/name\" or the default auth mode (explicitly set permitted peers or use static target)");
        ABORT_FINALIZE(RS_RET_PARAM_ERROR);
    }

finalize_it:
    RETiRet;
}


BEGINnewActInst
    struct cnfparamvals *pvals;
    uchar *tplToUse;
    char *cstr;
    int i;
    rsRetVal localRet;
    int complevel = -1;
    CODESTARTnewActInst;
    DBGPRINTF("newActInst (omfwd)\n");

    pvals = nvlstGetParams(lst, &actpblk, NULL);
    if (pvals == NULL) {
        ABORT_FINALIZE(RS_RET_MISSING_CNFPARAMS);
    }

    if (Debug) {
        dbgprintf("action param blk in omfwd:\n");
        cnfparamsPrint(&actpblk, pvals);
    }

    CHKiRet(createInstance(&pData));
    setInstParamDefaults(pData);

    pData->nPorts = 0; /* we need this to detect missing port param */

    for (i = 0; i < actpblk.nParams; ++i) {
        if (!pvals[i].bUsed) continue;
        if (!strcmp(actpblk.descr[i].name, "target")) {
            const int nTargets = pvals[i].val.d.ar->nmemb; /* keep static analyzer happy */
            pData->nTargets = nTargets;
            CHKmalloc(pData->target_name = (char **)calloc(pData->nTargets, sizeof(char *)));
            for (int j = 0; j < nTargets; ++j) {
                CHKmalloc(pData->target_name[j] = (char *)es_str2cstr(pvals[i].val.d.ar->arr[j], NULL));
            }
        } else if (!strcmp(actpblk.descr[i].name, "targetsrv")) {
            CHKmalloc(pData->targetSrv = es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "address")) {
            CHKiRet(construct_source_policy(pData, pvals[i].val.d.ar));
        } else if (!strcmp(actpblk.descr[i].name, "device")) {
            CHKmalloc(pData->device = es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "port")) {
            pData->nPorts = pvals[i].val.d.ar->nmemb;
            CHKmalloc(pData->ports = (char **)calloc(pData->nPorts, sizeof(char *)));
            for (int j = 0; j < pData->nPorts; ++j) {
                CHKmalloc(pData->ports[j] = (char *)es_str2cstr(pvals[i].val.d.ar->arr[j], NULL));
            }
        } else if (!strcmp(actpblk.descr[i].name, "protocol")) {
            if (!es_strcasebufcmp(pvals[i].val.d.estr, (uchar *)"udp", 3)) {
                pData->protocol = FORW_UDP;
            } else if (!es_strcasebufcmp(pvals[i].val.d.estr, (uchar *)"tcp", 3)) {
                localRet = loadTCPSupport();
                if (localRet != RS_RET_OK) {
                    LogError(0, localRet,
                             "could not activate network stream modules for TCP "
                             "(internal error %d) - are modules missing?",
                             localRet);
                    ABORT_FINALIZE(localRet);
                }
                pData->protocol = FORW_TCP;
            } else {
                uchar *str;
                CHKmalloc(str = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
                LogError(0, RS_RET_INVLD_PROTOCOL, "omfwd: invalid protocol \"%s\"", str);
                free(str);
                ABORT_FINALIZE(RS_RET_INVLD_PROTOCOL);
            }
        } else if (!strcmp(actpblk.descr[i].name, "networknamespace")) {
            CHKmalloc(pData->network_namespace = es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "tcp_framing")) {
            if (!es_strcasebufcmp(pvals[i].val.d.estr, (uchar *)"traditional", 11)) {
                pData->tcp_framing = TCP_FRAMING_OCTET_STUFFING;
            } else if (!es_strcasebufcmp(pvals[i].val.d.estr, (uchar *)"octet-counted", 13)) {
                pData->tcp_framing = TCP_FRAMING_OCTET_COUNTING;
            } else {
                uchar *str;
                CHKmalloc(str = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
                LogError(0, RS_RET_CNF_INVLD_FRAMING, "omfwd: invalid framing \"%s\"", str);
                free(str);
                ABORT_FINALIZE(RS_RET_CNF_INVLD_FRAMING);
            }
        } else if (!strcmp(actpblk.descr[i].name, "rebindinterval")) {
            pData->iRebindInterval = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "keepalive")) {
            pData->bKeepAlive = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "keepalive.probes")) {
            pData->iKeepAliveProbes = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "keepalive.interval")) {
            pData->iKeepAliveIntvl = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "keepalive.time")) {
            pData->iKeepAliveTime = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "tcp_user_timeout")) {
            pData->tcp_user_timeout_ms = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "conerrskip")) {
            pData->iConErrSkip = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "gnutlsprioritystring")) {
            CHKmalloc(pData->gnutlsPriorityString = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "streamdriver") ||
                   !strcmp(actpblk.descr[i].name, "streamdriver.name")) {
            CHKmalloc(pData->pszStrmDrvr = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "streamdrivermode") ||
                   !strcmp(actpblk.descr[i].name, "streamdriver.mode")) {
            pData->iStrmDrvrMode = pvals[i].val.d.n;
            pData->bStrmDrvrModeSet = 1;
        } else if (!strcmp(actpblk.descr[i].name, "streamdriver.CheckExtendedKeyPurpose")) {
            pData->iStrmDrvrExtendedCertCheck = pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "streamdriver.PrioritizeSAN")) {
            pData->iStrmDrvrSANPreference = pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "streamdriver.TlsVerifyDepth")) {
            if (pvals[i].val.d.n >= 2) {
                pData->iStrmTlsVerifyDepth = pvals[i].val.d.n;
            } else {
                parser_errmsg("streamdriver.TlsVerifyDepth must be 2 or higher but is %d", (int)pvals[i].val.d.n);
            }
        } else if (!strcmp(actpblk.descr[i].name, "streamdriverauthmode") ||
                   !strcmp(actpblk.descr[i].name, "streamdriver.authmode")) {
            CHKmalloc(pData->pszStrmDrvrAuthMode = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "streamdriver.permitexpiredcerts")) {
            uchar *val;
            CHKmalloc(val = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
            if (es_strcasebufcmp(pvals[i].val.d.estr, (uchar *)"off", 3) &&
                es_strcasebufcmp(pvals[i].val.d.estr, (uchar *)"on", 2) &&
                es_strcasebufcmp(pvals[i].val.d.estr, (uchar *)"warn", 4)) {
                parser_errmsg(
                    "streamdriver.permitExpiredCerts must be 'warn', 'off' or 'on' "
                    "but is '%s' - ignoring parameter, using 'off' instead.",
                    val);
                free(val);
            } else {
                pData->pszStrmDrvrPermitExpiredCerts = val;
            }
        } else if (!strcmp(actpblk.descr[i].name, "streamdriverremotesni") ||
                   !strcmp(actpblk.descr[i].name, "streamdriver.remotesni")) {
            CHKmalloc(pData->pszStrmDrvrRemoteSNI = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "streamdriver.cafile")) {
            CHKmalloc(pData->pszStrmDrvrCAFile = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "streamdriver.crlfile")) {
            CHKmalloc(pData->pszStrmDrvrCRLFile = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "streamdriver.caextrafiles")) {
            CHKmalloc(pData->pszStrmDrvrCAExtraFiles = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "streamdriver.keyfile")) {
            CHKmalloc(pData->pszStrmDrvrKeyFile = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "streamdriver.certfile")) {
            CHKmalloc(pData->pszStrmDrvrCertFile = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "streamdriverpermittedpeers")) {
            uchar *start, *str;
            uchar *p;
            int lenStr;
            CHKmalloc(str = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
            start = str;
            lenStr = ustrlen(start); /* we need length after '\0' has been dropped... */
            while (lenStr > 0) {
                p = start;
                while (*p && *p != ',' && lenStr--) p++;
                if (*p == ',') {
                    *p = '\0';
                }
                if (*start == '\0') {
                    DBGPRINTF("omfwd: ignoring empty permitted peer\n");
                } else {
                    dbgprintf("omfwd: adding permitted peer: '%s'\n", start);
                    iRet = net.AddPermittedPeer(&(pData->pPermPeers), start);
                    if (iRet != RS_RET_OK) {
                        free(str);
                        FINALIZE;
                    }
                }
                start = p + 1;
                if (lenStr) --lenStr;
            }
            free(str);
        } else if (!strcmp(actpblk.descr[i].name, "ziplevel")) {
            complevel = pvals[i].val.d.n;
            if (complevel >= 0 && complevel <= 10) {
                pData->compressionLevel = complevel;
                pData->compressionMode = COMPRESS_SINGLE_MSG;
            } else {
                LogError(0, NO_ERRCODE,
                         "Invalid ziplevel %d specified in "
                         "forwarding action - NOT turning on compression.",
                         complevel);
            }
        } else if (!strcmp(actpblk.descr[i].name, "tcp_framedelimiter")) {
            if (pvals[i].val.d.n > 255) {
                parser_errmsg("tcp_frameDelimiter must be below 255 but is %d", (int)pvals[i].val.d.n);
                ABORT_FINALIZE(RS_RET_PARAM_ERROR);
            }
            pData->tcp_framingDelimiter = (uchar)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "resendlastmsgonreconnect")) {
            pData->bResendLastOnRecon = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "extendedconnectioncheck")) {
            pData->bExtendedConnCheck = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "udp.sendtoall")) {
            pData->bSendToAll = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "udp.senddelay")) {
            pData->iUDPSendDelay = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "udp.sendbuf")) {
            pData->UDPSendBuf = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "template")) {
            CHKmalloc(pData->tplName = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "compression.stream.flushontxend")) {
            pData->strmCompFlushOnTxEnd = (sbool)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "compression.driver")) {
            CHKmalloc(cstr = es_str2cstr(pvals[i].val.d.estr, NULL));
            if (!strcasecmp(cstr, "zlib")) {
                pData->compressionDriver = COMPRESS_DRIVER_ZLIB;
            } else if (!strcasecmp(cstr, "zstd")) {
#ifdef ENABLE_LIBZSTD
                pData->compressionDriver = COMPRESS_DRIVER_ZSTD;
#else
                LogError(0, RS_RET_PARAM_ERROR,
                         "omfwd: compression.driver=\"zstd\" requires rsyslog to be built with libzstd support");
                free(cstr);
                ABORT_FINALIZE(RS_RET_PARAM_ERROR);
#endif
            } else {
                LogError(0, RS_RET_PARAM_ERROR,
                         "omfwd: invalid value for 'compression.driver' "
                         "parameter (given is '%s')",
                         cstr);
                free(cstr);
                ABORT_FINALIZE(RS_RET_PARAM_ERROR);
            }
            free(cstr);
        } else if (!strcmp(actpblk.descr[i].name, "compression.mode")) {
            CHKmalloc(cstr = es_str2cstr(pvals[i].val.d.estr, NULL));
            if (!strcasecmp(cstr, "stream:always")) {
                pData->compressionMode = COMPRESS_STREAM_ALWAYS;
            } else if (!strcasecmp(cstr, "none")) {
                pData->compressionMode = COMPRESS_NEVER;
            } else if (!strcasecmp(cstr, "single")) {
                pData->compressionMode = COMPRESS_SINGLE_MSG;
            } else {
                LogError(0, RS_RET_PARAM_ERROR,
                         "omfwd: invalid value for 'compression.mode' "
                         "parameter (given is '%s')",
                         cstr);
                free(cstr);
                ABORT_FINALIZE(RS_RET_PARAM_ERROR);
            }
            free(cstr);
        } else if (!strcmp(actpblk.descr[i].name, "ipfreebind")) {
            pData->ipfreebind = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "pool.resumeinterval")) {
            pData->poolResumeInterval = (unsigned int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "pool.policy")) {
            uchar *pol;
            CHKmalloc(pol = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
            if (!strcasecmp((char *)pol, "roundrobin")) {
                pData->pool_policy = POOL_RR;
            } else if (!strcasecmp((char *)pol, "hash")) {
                pData->pool_policy = POOL_HASH;
            } else {
                LogError(0, RS_RET_PARAM_ERROR,
                         "omfwd: invalid value for 'pool.policy' parameter "
                         "(given is '%s', expected 'roundrobin' or 'hash')",
                         pol);
                free(pol);
                ABORT_FINALIZE(RS_RET_PARAM_ERROR);
            }
            free(pol);
        } else if (!strcmp(actpblk.descr[i].name, "pool.hashkey")) {
            CHKmalloc(pData->pool_hash_key_tpl = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "ratelimit.burst")) {
            pData->ratelimitBurst = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "ratelimit.interval")) {
            pData->ratelimitInterval = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "ratelimit.name")) {
            CHKmalloc(pData->pszRatelimitName = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else {
            LogError(0, RS_RET_INTERNAL_ERROR, "omfwd: program error, non-handled parameter '%s'",
                     actpblk.descr[i].name);
        }
    }

    if (pData->protocol == FORW_TCP && pData->udp_source_name != NULL) {
        parser_errmsg("omfwd: TCP source addresses must be numeric");
        ABORT_FINALIZE(RS_RET_INVALID_IP);
    }

    if (pData->pszRatelimitName != NULL) {
        if (pData->ratelimitInterval != -1 || pData->ratelimitBurst != -1) {
            LogError(0, RS_RET_INVALID_PARAMS,
                     "omfwd: ratelimit.name is mutually exclusive with "
                     "ratelimit.interval and ratelimit.burst - using ratelimit.name");
        }
        pData->ratelimitInterval = 0;
        pData->ratelimitBurst = 0;
    } else {
        if (pData->ratelimitInterval == -1) pData->ratelimitInterval = 0;
        if (pData->ratelimitBurst == -1) pData->ratelimitBurst = 200;
    }

    if (pData->targetSrv != NULL && pData->target_name != NULL) {
        LogError(0, RS_RET_PARAM_ERROR, "omfwd: target and targetSrv are mutually exclusive");
        ABORT_FINALIZE(RS_RET_PARAM_ERROR);
    }

    if (pData->targetSrv == NULL && pData->target_name == NULL) {
        LogError(0, RS_RET_PARAM_ERROR, "omfwd: either target or targetSrv must be specified");
        ABORT_FINALIZE(RS_RET_PARAM_ERROR);
    }

    CHKiRet(applyModuleTlsDefaults(pData, loadModConf));
    CHKiRet(applySecureDefaultsToForwarding(pData));

    if (pData->targetSrv != NULL) {
        if (pData->ports != NULL) {
            parser_warnmsg("omfwd: targetSrv was set, ignoring explicit port list");
            freeConfiguredPorts(pData);
        }
        CHKiRet(validateTargetSrvTlsAuth(pData));
        CHKiRet(resolveSrvTargets(pData));
    }

    if (pData->protocol == FORW_UDP && pData->nTargets > 1) {
        parser_warnmsg(
            "you have defined %d targets. Multiple targets are ONLY "
            "supported in TCP mode ignoring all but the first target in UDP mode",
            pData->nTargets);
    }

    /* check if no port is set. If so, we use the IANA-assigned port of 514 */
    if (pData->nPorts == 0) {
        pData->nPorts = 1;
        CHKmalloc(pData->ports = (char **)calloc(pData->nPorts, sizeof(char *)));
        CHKmalloc(pData->ports[0] = strdup("514"));
    }

    if (pData->nPorts > pData->nTargets) {
        parser_warnmsg(
            "defined %d ports, but only %d targets - ignoring "
            "extra ports",
            pData->nPorts, pData->nTargets);
    }

    if (pData->nPorts < pData->nTargets) {
        parser_warnmsg(
            "defined %d ports, but %d targets - using port %s "
            "as default for the additional targets",
            pData->nPorts, pData->nTargets, pData->ports[0]);
    }

    if (complevel != -1) {
        pData->compressionLevel = complevel;
        if (pData->compressionMode == COMPRESS_NEVER) {
            /* to keep compatible with pre-7.3.11, only setting the
             * compresion level means old-style single-message mode.
             */
            pData->compressionMode = COMPRESS_SINGLE_MSG;
        }
    }

    if (pData->compressionDriver == COMPRESS_DRIVER_ZSTD && pData->compressionMode != COMPRESS_STREAM_ALWAYS) {
        LogError(0, RS_RET_PARAM_ERROR,
                 "omfwd: compression.driver=\"zstd\" is supported only with "
                 "compression.mode=\"stream:always\"");
        ABORT_FINALIZE(RS_RET_PARAM_ERROR);
    }

    if (pData->compressionDriver == COMPRESS_DRIVER_ZSTD && pData->compressionMode == COMPRESS_STREAM_ALWAYS &&
        pData->compressionLevel == 0) {
        LogError(0, RS_RET_PARAM_ERROR,
                 "omfwd: compression.driver=\"zstd\" with compression.mode=\"stream:always\" requires non-zero "
                 "zipLevel because libzstd treats level 0 as its default compression level");
        ABORT_FINALIZE(RS_RET_PARAM_ERROR);
    }

    if (pData->pool_policy == POOL_HASH && pData->protocol == FORW_UDP) {
        /* UDPSend() always uses target[0]. Accepting hash here would load
         * a config that silently does not shard. Default protocol is UDP. */
        LogError(0, RS_RET_PARAM_ERROR,
                 "omfwd: pool.policy=\"hash\" requires protocol=\"tcp\" "
                 "(UDP forwarding uses only the first target)");
        ABORT_FINALIZE(RS_RET_PARAM_ERROR);
    }

    if (pData->pool_policy == POOL_HASH && pData->compressionMode >= COMPRESS_STREAM_ALWAYS) {
        /* A retried stream-compressed write would deflate the same input
         * again and offer different bytes than the write it repeats. */
        LogError(0, RS_RET_PARAM_ERROR,
                 "omfwd: pool.policy=\"hash\" cannot be combined with "
                 "compression.mode=\"stream:always\"");
        ABORT_FINALIZE(RS_RET_PARAM_ERROR);
    }

    if (pData->pool_policy == POOL_HASH && pData->pool_hash_key_tpl == NULL) {
        LogError(0, RS_RET_PARAM_ERROR,
                 "omfwd: pool.policy=\"hash\" requires pool.hashkey to name the "
                 "template that renders the routing key");
        ABORT_FINALIZE(RS_RET_PARAM_ERROR);
    }

    /* pool.policy="hash" needs a 2nd template (index 1) to render the routing key */
    pData->num_tpls = (pData->pool_policy == POOL_HASH) ? 2 : 1;
    CODE_STD_STRING_REQUESTnewActInst(pData->num_tpls);

    tplToUse = ustrdup((pData->tplName == NULL) ? getDfltTpl() : pData->tplName);
    CHKiRet(OMSRsetEntry(*ppOMSR, 0, tplToUse, OMSR_NO_RQD_TPL_OPTS));
    if (pData->num_tpls == 2) {
        CHKiRet(OMSRsetEntry(*ppOMSR, 1, ustrdup(pData->pool_hash_key_tpl), OMSR_NO_RQD_TPL_OPTS));
    }

    if (pData->bSendToAll == -1) {
        pData->bSendToAll = send_to_all;
    } else {
        if (pData->protocol == FORW_TCP) {
            LogError(0, RS_RET_PARAM_ERROR,
                     "omfwd: parameter udp.sendToAll "
                     "cannot be used with tcp transport -- ignored");
        }
    }

    warnIfNonTlsForwardingConfigured(pData);

    if (pData->pszRatelimitName != NULL) {
        CHKiRet(ratelimitNewFromConfig(&pData->ratelimiter, loadModConf->pConf, (char *)pData->pszRatelimitName,
                                       "omfwd", NULL));
        ratelimitSetNoTimeCache(pData->ratelimiter);
    } else if (pData->ratelimitInterval > 0) {
        CHKiRet(ratelimitNew(&pData->ratelimiter, "omfwd", NULL));
        ratelimitSetLinuxLike(pData->ratelimiter, (unsigned)pData->ratelimitInterval, (unsigned)pData->ratelimitBurst);
        ratelimitSetNoTimeCache(pData->ratelimiter);
    }

    setupInstStatsCtrs(pData);

    CODE_STD_FINALIZERnewActInst;
    cnfparamvalsDestruct(pvals, &actpblk);
ENDnewActInst


BEGINparseSelectorAct
    uchar *q;
    int i;
    rsRetVal localRet;
    struct addrinfo;
    TCPFRAMINGMODE tcp_framing = TCP_FRAMING_OCTET_STUFFING;
    CODESTARTparseSelectorAct;
    CODE_STD_STRING_REQUESTparseSelectorAct(1) if (*p != '@') ABORT_FINALIZE(RS_RET_CONFLINE_UNPROCESSED);

    CHKiRet(createInstance(&pData));
    pData->tcp_framingDelimiter = '\n';

    ++p; /* eat '@' */
    if (*p == '@') { /* indicator for TCP! */
        if (cs.permittedPeersResult != RS_RET_OK) {
            LogError(0, cs.permittedPeersResult,
                     "omfwd: invalid permitted peer configuration; legacy TCP action rejected");
            ABORT_FINALIZE(cs.permittedPeersResult);
        }
        localRet = loadTCPSupport();
        if (localRet != RS_RET_OK) {
            LogError(0, localRet,
                     "could not activate network stream modules for TCP "
                     "(internal error %d) - are modules missing?",
                     localRet);
            ABORT_FINALIZE(localRet);
        }
        pData->protocol = FORW_TCP;
        ++p; /* eat this '@', too */
    } else {
        pData->protocol = FORW_UDP;
    }
    /* we are now after the protocol indicator. Now check if we should
     * use compression. We begin to use a new option format for this:
     * @(option,option)host:port
     * The first option defined is "z[0..9]" where the digit indicates
     * the compression level. If it is not given, 9 (best compression) is
     * assumed. An example action statement might be:
     * @@(z5,o)127.0.0.1:1400
     * Which means send via TCP with medium (5) compresion (z) to the local
     * host on port 1400. The '0' option means that octet-couting (as in
     * IETF I-D syslog-transport-tls) is to be used for framing (this option
     * applies to TCP-based syslog only and is ignored when specified with UDP).
     * That is not yet implemented.
     * rgerhards, 2006-12-07
     * In order to support IPv6 addresses, we must introduce an extension to
     * the hostname. If it is in square brackets, whatever is in them is treated as
     * the hostname - without any exceptions ;) -- rgerhards, 2008-08-05
     */
    if (*p == '(') {
        /* at this position, it *must* be an option indicator */
        do {
            ++p; /* eat '(' or ',' (depending on when called) */
            /* check options */
            if (*p == 'z') { /* compression */
                ++p; /* eat */
                if (isdigit((int)*p)) {
                    int iLevel;
                    iLevel = *p - '0';
                    ++p; /* eat */
                    pData->compressionLevel = iLevel;
                    pData->compressionMode = COMPRESS_SINGLE_MSG;
                } else {
                    LogError(0, NO_ERRCODE,
                             "Invalid compression level '%c' specified in "
                             "forwarding action - NOT turning on compression.",
                             *p);
                }
            } else if (*p == 'o') { /* octet-couting based TCP framing? */
                ++p; /* eat */
                /* no further options settable */
                tcp_framing = TCP_FRAMING_OCTET_COUNTING;
            } else { /* invalid option! Just skip it... */
                LogError(0, NO_ERRCODE, "Invalid option %c in forwarding action - ignoring.", *p);
                ++p; /* eat invalid option */
            }
            /* the option processing is done. We now do a generic skip
             * to either the next option or the end of the option
             * block.
             */
            while (*p && *p != ')' && *p != ',') ++p; /* just skip it */
        } while (*p && *p == ','); /* Attention: do.. while() */
        if (*p == ')')
            ++p; /* eat terminator, on to next */
        else
            /* we probably have end of string - leave it for the rest
             * of the code to handle it (but warn the user)
             */
            LogError(0, NO_ERRCODE, "Option block not terminated in forwarding action.");
    }

    /* extract the host first (we do a trick - we replace the ';' or ':' with a '\0')
     * now skip to port and then template name. rgerhards 2005-07-06
     */
    if (*p == '[') { /* everything is hostname upto ']' */
        ++p; /* skip '[' */
        for (q = p; *p && *p != ']'; ++p) /* JUST SKIP */
            ;
        if (*p == ']') {
            *p = '\0'; /* trick to obtain hostname (later)! */
            ++p; /* eat it */
        }
    } else { /* traditional view of hostname */
        for (q = p; *p && *p != ';' && *p != ':' && *p != '#'; ++p) /* JUST SKIP */
            ;
    }

    pData->tcp_framing = tcp_framing;
    pData->ports = NULL;
    pData->network_namespace = NULL;

    CHKmalloc(pData->target_name = (char **)malloc(sizeof(char *) * pData->nTargets));
    CHKmalloc(pData->ports = (char **)calloc(pData->nTargets, sizeof(char *)));

    if (*p == ':') { /* process port */
        uchar *tmp;

        *p = '\0'; /* trick to obtain hostname (later)! */
        tmp = ++p;
        for (i = 0; *p && isdigit((int)*p); ++p, ++i) /* SKIP AND COUNT */
            ;
        pData->ports[0] = malloc(i + 1);
        if (pData->ports[0] == NULL) {
            LogError(0, NO_ERRCODE,
                     "Could not get memory to store syslog forwarding port, "
                     "using default port, results may not be what you intend");
            /* we leave f_forw.port set to NULL, this is then handled below */
        } else {
            memcpy(pData->ports[0], tmp, i);
            *(pData->ports[0] + i) = '\0';
        }
    }
    /* check if no port is set. If so, we use the IANA-assigned port of 514 */
    if (pData->ports[0] == NULL) {
        CHKmalloc(pData->ports[0] = strdup("514"));
    }

    /* now skip to template */
    while (*p && *p != ';' && *p != '#' && !isspace((int)*p)) ++p; /*JUST SKIP*/

    if (*p == ';' || *p == '#' || isspace(*p)) {
        uchar cTmp = *p;
        *p = '\0'; /* trick to obtain hostname (later)! */
        CHKmalloc(pData->target_name[0] = strdup((char *)q));
        *p = cTmp;
    } else {
        CHKmalloc(pData->target_name[0] = strdup((char *)q));
    }
    /* We have a port at ports[0], so we must tell the module it is allocated.
     * Otherwise, the port would not be freed.
     */
    pData->nPorts = 1;

    /* copy over config data as needed */
    pData->iRebindInterval = (pData->protocol == FORW_TCP) ? cs.iTCPRebindInterval : cs.iUDPRebindInterval;

    pData->bKeepAlive = cs.bKeepAlive;
    pData->iKeepAliveProbes = cs.iKeepAliveProbes;
    pData->iKeepAliveIntvl = cs.iKeepAliveIntvl;
    pData->iKeepAliveTime = cs.iKeepAliveTime;
    pData->iConErrSkip = cs.iConErrSkip;

    /* process template */
    CHKiRet(cflineParseTemplateName(&p, *ppOMSR, 0, OMSR_NO_RQD_TPL_OPTS, getDfltTpl()));

    if (pData->protocol == FORW_TCP) {
        pData->bResendLastOnRecon = cs.bResendLastOnRecon;
        pData->iStrmDrvrMode = cs.iStrmDrvrMode;
        pData->bStrmDrvrModeSet = cs.bStrmDrvrModeSet;
        if (cs.pszStrmDrvrRemoteSNI != NULL) {
            CHKmalloc(pData->pszStrmDrvrRemoteSNI = (uchar *)strdup((char *)cs.pszStrmDrvrRemoteSNI));
        }
        if (cs.pPermPeers != NULL) {
            pData->pPermPeers = cs.pPermPeers;
            cs.pPermPeers = NULL;
        }
    }
    CHKiRet(applyModuleTlsDefaults(pData, loadModConf));
    CHKiRet(applySecureDefaultsToForwarding(pData));
    warnIfNonTlsForwardingConfigured(pData);
    CODE_STD_FINALIZERparseSelectorAct if (iRet == RS_RET_OK) {
        setupInstStatsCtrs(pData);
    }
ENDparseSelectorAct


/* a common function to free our configuration variables - used both on exit
 * and on $ResetConfig processing. -- rgerhards, 2008-05-16
 */
static void freeConfigVars(void) {
    free(cs.pszStrmDrvr);
    cs.pszStrmDrvr = NULL;
    free(cs.pszStrmDrvrAuthMode);
    cs.pszStrmDrvrAuthMode = NULL;
    free(cs.pszStrmDrvrRemoteSNI);
    cs.pszStrmDrvrRemoteSNI = NULL;
    net.DestructPermittedPeers(&cs.pPermPeers);
    cs.permittedPeersResult = RS_RET_OK;
}


BEGINmodExit
    CODESTARTmodExit;
    /* release what we no longer need */
    objRelease(glbl, CORE_COMPONENT);
    freeConfigVars();
    objRelease(net, LM_NET_FILENAME);
    objRelease(netstrm, LM_NETSTRMS_FILENAME);
    objRelease(netstrms, LM_NETSTRMS_FILENAME);
    objRelease(tcpclt, LM_TCPCLT_FILENAME);
    objRelease(statsobj, CORE_COMPONENT);
ENDmodExit


/* Retain the existing local queue restriction for actions that specify a
 * network namespace. */
static rsRetVal local_queue_check_action(void *const instance) {
    const instanceData *const pData = instance;
    return pData->network_namespace != NULL ? RS_RET_LOCAL_QUEUE_CONFIG : RS_RET_OK;
}

BEGINqueryEtryPt
    CODESTARTqueryEtryPt;
    if (!strcmp((char *)name, "localQueueCheckAction")) *pEtryPoint = (rsRetVal(*)())local_queue_check_action;
    CODEqueryEtryPt_STD_OMODTX_QUERIES;
    CODEqueryEtryPt_STD_OMOD8_QUERIES;
    CODEqueryEtryPt_SetActionInfo_IF_OMOD_QUERIES;
    CODEqueryEtryPt_STD_CONF2_QUERIES;
    CODEqueryEtryPt_STD_CONF2_setModCnf_QUERIES;
    CODEqueryEtryPt_STD_CONF2_OMOD_QUERIES;
ENDqueryEtryPt


/* Reset config variables for this module to default values.
 * rgerhards, 2008-03-28
 */
static rsRetVal resetConfigVariables(uchar __attribute__((unused)) * pp, void __attribute__((unused)) * pVal) {
    freeConfigVars();

    /* we now must reset all non-string values */
    cs.iStrmDrvrMode = 0;
    cs.bStrmDrvrModeSet = 0;
    cs.bResendLastOnRecon = 0;
    cs.iUDPRebindInterval = 0;
    cs.iTCPRebindInterval = 0;
    cs.bKeepAlive = 0;
    cs.iKeepAliveProbes = 0;
    cs.iKeepAliveIntvl = 0;
    cs.iKeepAliveTime = 0;
    cs.iConErrSkip = 0;

    return RS_RET_OK;
}


BEGINmodInitNoPredecl(Fwd)
    CODESTARTmodInit;
    INITLegCnfVars;
    *ipIFVersProvided = CURR_MOD_IF_VERSION; /* we only support the current interface specification */
    CODEmodInit_QueryRegCFSLineHdlr CHKiRet(objUse(glbl, CORE_COMPONENT));
    CHKiRet(objUse(net, LM_NET_FILENAME));
    CHKiRet(objUse(statsobj, CORE_COMPONENT));
    CHKiRet(objUse(datetime, CORE_COMPONENT));

    CHKiRet(
        regCfSysLineHdlr((uchar *)"actionforwarddefaulttemplate", 0, eCmdHdlrGetWord, setLegacyDfltTpl, NULL, NULL));
    CHKiRet(
        regCfSysLineHdlr((uchar *)"actionsendtcprebindinterval", 0, eCmdHdlrInt, NULL, &cs.iTCPRebindInterval, NULL));
    CHKiRet(
        regCfSysLineHdlr((uchar *)"actionsendudprebindinterval", 0, eCmdHdlrInt, NULL, &cs.iUDPRebindInterval, NULL));
    CHKiRet(regCfSysLineHdlr((uchar *)"actionsendtcpkeepalive", 0, eCmdHdlrBinary, NULL, &cs.bKeepAlive, NULL));
    CHKiRet(
        regCfSysLineHdlr((uchar *)"actionsendtcpkeepalive_probes", 0, eCmdHdlrInt, NULL, &cs.iKeepAliveProbes, NULL));
    CHKiRet(regCfSysLineHdlr((uchar *)"actionsendtcpkeepalive_intvl", 0, eCmdHdlrInt, NULL, &cs.iKeepAliveIntvl, NULL));
    CHKiRet(regCfSysLineHdlr((uchar *)"actionsendtcpkeepalive_time", 0, eCmdHdlrInt, NULL, &cs.iKeepAliveTime, NULL));
    CHKiRet(regCfSysLineHdlr((uchar *)"actionsendstreamdriver", 0, eCmdHdlrGetWord, NULL, &cs.pszStrmDrvr, NULL));
    CHKiRet(regCfSysLineHdlr((uchar *)"actionsendstreamdrivermode", 0, eCmdHdlrInt, setLegacyStrmDrvrMode, NULL, NULL));
    CHKiRet(regCfSysLineHdlr((uchar *)"actionsendstreamdriverauthmode", 0, eCmdHdlrGetWord, NULL,
                             &cs.pszStrmDrvrAuthMode, NULL));
    CHKiRet(regCfSysLineHdlr((uchar *)"actionsendstreamdriverremotesni", 0, eCmdHdlrGetWord, NULL,
                             &cs.pszStrmDrvrRemoteSNI, NULL));
    CHKiRet(regCfSysLineHdlr((uchar *)"actionsendstreamdriverpermittedpeer", 0, eCmdHdlrGetWord, setPermittedPeer, NULL,
                             NULL));
    CHKiRet(regCfSysLineHdlr((uchar *)"actionsendresendlastmsgonreconnect", 0, eCmdHdlrBinary, NULL,
                             &cs.bResendLastOnRecon, NULL));
    CHKiRet(omsdRegCFSLineHdlr((uchar *)"resetconfigvariables", 1, eCmdHdlrCustomHandler, resetConfigVariables, NULL,
                               STD_LOADABLE_MODULE_ID));
ENDmodInit
