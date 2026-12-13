/* SPDX-License-Identifier: Apache-2.0 */
/* Licensed under the Apache License, Version 2.0. See COPYING.ASL20. */
/* imbeats.c
 * Input module for Elastic Beats / Lumberjack v2.
 *
 * Transport and TLS are delegated to the netstrm subsystem. Protocol parsing,
 * JSON decoding, and ACK timing live here.
 */
#include "config.h"
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <errno.h>
#include <ctype.h>
#include <inttypes.h>
#include <limits.h>
#include <stdint.h>
#include <time.h>
#include <unistd.h>
#include <pthread.h>
#include <poll.h>
#if defined(HAVE_SYS_EPOLL_H) && defined(HAVE_EPOLL_CREATE)
    #include <sys/epoll.h>
#endif
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <libfastjson/json.h>
#include <libfastjson/json_tokener.h>

#include "rsyslog.h"
#include "cfsysline.h"
#include "module-template.h"
#include "errmsg.h"
#include "unicode-helper.h"
#include "net.h"
#include "netstrm.h"
#include "ruleset.h"
#include "prop.h"
#include "statsobj.h"
#include "msg.h"
#include "dirty.h"
#include "glbl.h"
#include "ratelimit.h"
#include "srUtils.h"
#include "tcpsrv.h"

#include "lj_parser.h"
#include "seqnum.h"

MODULE_TYPE_INPUT;
MODULE_TYPE_NOKEEP;
MODULE_CNFNAME("imbeats")

#define IMBEATS_DEFAULT_MAX_WINDOW_SIZE 8192
#define IMBEATS_MAX_WINDOW_SIZE_LIMIT 1000000
#define IMBEATS_DEFAULT_MAX_FRAME_SIZE (10 * 1024 * 1024)
#define IMBEATS_DEFAULT_MAX_DECOMPRESSED_SIZE (64 * 1024 * 1024)
#define IMBEATS_DEFAULT_MAX_BATCH_BYTES IMBEATS_DEFAULT_MAX_DECOMPRESSED_SIZE
#define IMBEATS_MAX_BYTE_SIZE_LIMIT 200000000
#define IMBEATS_DEFAULT_MAX_IN_FLIGHT_BYTES (256 * 1024 * 1024)
#define IMBEATS_MAX_IN_FLIGHT_BYTES_LIMIT 2000000000
#define IMBEATS_DEFAULT_MAX_COMPRESSION_RATIO 256
/* first payload buffer size; the buffer (and its share of maxInFlightBytes)
 * then doubles only as bytes actually arrive, up to the announced length */
#define IMBEATS_PAYLOAD_INITIAL_CHUNK (64 * 1024)
#define IMBEATS_MAX_COMPRESSION_RATIO_LIMIT 1000000
#define IMBEATS_DEFAULT_IDLE_TIMEOUT 60
#define IMBEATS_DEFAULT_FRAME_TIMEOUT 30
#define IMBEATS_DEFAULT_WINDOW_TIMEOUT 300
#define IMBEATS_DEFAULT_MAX_SESSIONS 1000
#define IMBEATS_DEFAULT_WORKER_THREADS 2
#define IMBEATS_MAX_WORKER_THREADS 1024
#define IMBEATS_DEFAULT_STARVATION_MAX_READS 500
#define IMBEATS_ACCEPT_BATCH_LIMIT 64
/* Delay before a listener disarmed by an accept(2) error is retried. Errors
 * such as EMFILE, ENFILE or ENOMEM are usually transient; the delay prevents
 * an epoll busy loop while the pending connection stays readable. */
#define IMBEATS_ACCEPT_ERR_REARM_DELAY_MS 1000u

#if defined(HAVE_SYS_EPOLL_H) && defined(HAVE_EPOLL_CREATE)
    #define IMBEATS_HAVE_EPOLL 1
#endif

DEF_IMOD_STATIC_DATA;
DEFobjCurrIf(glbl) DEFobjCurrIf(net) DEFobjCurrIf(netstrm) DEFobjCurrIf(netstrms) DEFobjCurrIf(prop)
    DEFobjCurrIf(ruleset) DEFobjCurrIf(statsobj)

        typedef struct session_s session_t;
typedef struct imbeats_io_s imbeats_io_t;

/* Rate-limit classes for session-close diagnostics. Each class has its own
 * limiter so that, for example, a flood of protocol errors does not hide a
 * later timeout message. */
enum imbeatsLogClass {
    IMBEATS_LOG_PROTOCOL = 0,
    IMBEATS_LOG_LIMIT,
    IMBEATS_LOG_TIMEOUT,
    IMBEATS_LOG_ERROR,
    IMBEATS_LOG_MAXSESS,
    IMBEATS_LOG_CLASSES
};

/* At most one message per class and instance within this interval. */
#define IMBEATS_LOG_INTERVAL_MS 10000u
#define IMBEATS_CLOSE_REASON_LEN 192

typedef struct instanceConf_s {
    struct instanceConf_s *next;
    uchar *port;
    uchar *address;
    uchar *pszBindRuleset;
    ruleset_t *pBindRuleset;
    uchar *pszInputName;
    prop_t *pInputName;
    uchar *pszLstnPortFileName;
    char *pszNetworkNamespace;

    uchar *pszStrmDrvrName;
    int iStrmDrvrMode;
    uchar *pszStrmDrvrAuthMode;
    uchar *pszStrmDrvrPermitExpiredCerts;
    uchar *pszStrmDrvrCAFile;
    uchar *pszStrmDrvrCRLFile;
    uchar *pszStrmDrvrKeyFile;
    uchar *pszStrmDrvrCertFile;
    uchar *gnutlsPriorityString;
    permittedPeers_t *pPermPeersRoot;
    rsRetVal permittedPeersResult;
    sbool validated; /* calloc leaves partially parsed instances disabled */
    int iStrmDrvrExtendedCertCheck;
    int iStrmDrvrSANPreference;
    int iStrmTlsVerifyDepth;
    int iStrmTlsRevocationCheck;

    int bKeepAlive;
    int iKeepAliveIntvl;
    int iKeepAliveProbes;
    int iKeepAliveTime;
    uint32_t maxWindowSize;
    size_t maxFrameSize;
    size_t max_message_size; /* per-input raw message cap, 0 = global maxMessageSize */
    oversize_opts_t oversize; /* per-input oversizemsg.* overrides */
    size_t maxDecompressedSize;
    size_t maxBatchBytes;
    size_t maxInFlightBytes;
    size_t inFlightBytes;
    uint32_t maxCompressionRatio;
    unsigned idleTimeout;
    unsigned frameTimeout;
    unsigned windowTimeout;

    netstrms_t *pNS;
    netstrm_t **listeners;
    int *listener_socks;
    size_t listener_count;
    size_t listener_cap;
    imbeats_io_t *listener_descs;
    pthread_t listener_tid;
    int listener_running;
    pthread_mutex_t mut_startup;
    pthread_cond_t cond_startup;
    int startup_reported;
    int startup_proceed;
    rsRetVal startup_result;
    int shuttingDown;
    pthread_mutex_t mutSessions;
    pthread_mutex_t mutWork;
    pthread_cond_t condWork;
    int workShutdown;
    session_t *sessions;
    session_t *workHead;
    session_t *workTail;
    pthread_t *worker_tids;
    unsigned workerThreads;
    unsigned workersStarted;
    unsigned starvationMaxReads;
    unsigned maxSessions;
    unsigned activeSessions;
    /* log rate limiter state, protected by mutSessions */
    int logSeen[IMBEATS_LOG_CLASSES];
    uint64_t logLastMs[IMBEATS_LOG_CLASSES];
    unsigned logSuppressed[IMBEATS_LOG_CLASSES];
#if defined(IMBEATS_HAVE_EPOLL)
    int epoll_fd;
#endif
} instanceConf_t;

typedef struct modConfData_s {
    rsconf_t *pConf;
    instanceConf_t *root;
    instanceConf_t *tail;
} modConfData_t;

enum { IMBEATS_TMO_NONE = 0, IMBEATS_TMO_IDLE, IMBEATS_TMO_FRAME, IMBEATS_TMO_WINDOW };

struct session_s {
    instanceConf_t *inst;
    netstrm_t *pStrm;
    int done;
    int inWorkQueue;
    int sock;
    unsigned ioDirection;
    uint32_t lastAckedSeq;
    uchar *fromHostFQDN;
    prop_t *fromHost;
    prop_t *fromHostIP;
    prop_t *fromHostPort;
    char *fromHostIPStr;
    char *fromHostPortStr;
    imbeats_io_t *io;
    struct lj_batch_s batch;
    int batchActive;
    size_t submitIdx;
    uint32_t pendingSeq;
    unsigned char fixed[8];
    unsigned char *payload;
    size_t payload_len;
    size_t payload_alloc_len; /* bytes allocated and charged to the budget (incl. NUL) */
    size_t payload_filled; /* payload bytes received so far */
    unsigned char *io_buf;
    size_t io_need;
    size_t io_off;
    unsigned char ack[6];
    size_t ack_off;
    uint64_t lastProgressMs;
    uint64_t readStartMs;
    uint64_t windowStartMs;
    uint64_t queuedReadyMs; /* when queued with input known to be ready, else 0 */
    int awaitingNetwork;
    int timeoutsSuspended;
    int timedOut; /* 0 or the timeout kind, see IMBEATS_TMO_* */
    int closeClass;
    char closeReason[IMBEATS_CLOSE_REASON_LEN]; /* set once, before the session is closed for an error */
    enum {
        IMBEATS_ST_READ_WINDOW_HDR,
        IMBEATS_ST_READ_WINDOW_SIZE,
        IMBEATS_ST_READ_FRAME_HDR,
        IMBEATS_ST_READ_JSON_SEQ,
        IMBEATS_ST_READ_JSON_LEN,
        IMBEATS_ST_READ_JSON_PAYLOAD,
        IMBEATS_ST_READ_COMP_LEN,
        IMBEATS_ST_READ_COMP_PAYLOAD,
        IMBEATS_ST_SUBMIT_EVENTS,
        IMBEATS_ST_SEND_ACK
    } state;
    session_t *next;
    session_t *workNext;
};

struct imbeats_io_s {
    enum { IMBEATS_IO_LISTENER, IMBEATS_IO_SESSION } type;
    instanceConf_t *inst;
    session_t *sess;
    size_t listener_idx;
    /* Listener-thread only: set when an accept(2) error left the listener
     * disarmed; it is rearmed once rearm_due_ms has passed. */
    int rearm_pending;
    uint64_t rearm_due_ms;
};

static modConfData_t *loadModConf = NULL;
static modConfData_t *runModConf = NULL;
static prop_t *pInputName = NULL;

static struct cnfparamdescr modpdescr[] = {};
static struct cnfparamblk modpblk = {CNFPARAMBLK_VERSION, 0, modpdescr};

static struct cnfparamdescr inppdescr[] = {
    {"port", eCmdHdlrString, CNFPARAM_REQUIRED},
    {"address", eCmdHdlrString, 0},
    {"ruleset", eCmdHdlrString, 0},
    {"name", eCmdHdlrString, 0},
    {"listenportfilename", eCmdHdlrString, 0},
    {"networknamespace", eCmdHdlrString, 0},
    {"streamdriver.name", eCmdHdlrString, 0},
    {"streamdriver.mode", eCmdHdlrNonNegInt, 0},
    {"streamdriver.authmode", eCmdHdlrString, 0},
    {"streamdriver.permitexpiredcerts", eCmdHdlrString, 0},
    {"streamdriver.cafile", eCmdHdlrString, 0},
    {"streamdriver.crlfile", eCmdHdlrString, 0},
    {"streamdriver.keyfile", eCmdHdlrString, 0},
    {"streamdriver.certfile", eCmdHdlrString, 0},
    {"streamdriver.checkextendedkeypurpose", eCmdHdlrBinary, 0},
    {"streamdriver.prioritizesan", eCmdHdlrBinary, 0},
    {"streamdriver.tlsverifydepth", eCmdHdlrPositiveInt, 0},
    {"streamdriver.tlsrevocationcheck", eCmdHdlrBinary, 0},
    {"permittedpeer", eCmdHdlrArray, 0},
    {"keepalive", eCmdHdlrBinary, 0},
    {"keepalive.probes", eCmdHdlrNonNegInt, 0},
    {"keepalive.time", eCmdHdlrNonNegInt, 0},
    {"keepalive.interval", eCmdHdlrNonNegInt, 0},
    {"gnutlsprioritystring", eCmdHdlrString, 0},
    {"maxwindowsize", eCmdHdlrPositiveInt, 0},
    {"maxframesize", eCmdHdlrPositiveInt, 0},
    {"maxmessagesize", eCmdHdlrSize, 0},
    {"oversizemsg.errorfile", eCmdHdlrGetWord, 0},
    {"oversizemsg.errorfile.rotation.sizelimit", eCmdHdlrSize, 0},
    {"oversizemsg.report", eCmdHdlrBinary, 0},
    {"oversizemsg.input.mode", eCmdHdlrGetWord, 0},
    {"maxdecompressedsize", eCmdHdlrPositiveInt, 0},
    {"maxbatchbytes", eCmdHdlrPositiveInt, 0},
    {"maxinflightbytes", eCmdHdlrPositiveInt, 0},
    {"maxcompressionratio", eCmdHdlrPositiveInt, 0},
    {"idletimeout", eCmdHdlrNonNegInt, 0},
    {"frametimeout", eCmdHdlrNonNegInt, 0},
    {"windowtimeout", eCmdHdlrNonNegInt, 0},
    {"maxsessions", eCmdHdlrPositiveInt, 0},
    {"workerthreads", eCmdHdlrPositiveInt, 0},
    {"starvationprotection.maxreads", eCmdHdlrNonNegInt, 0},
};
static struct cnfparamblk inppblk = {CNFPARAMBLK_VERSION, sizeof(inppdescr) / sizeof(inppdescr[0]), inppdescr};

static struct {
    statsobj_t *stats;
    STATSCOUNTER_DEF(ctrConnectionsAccepted, mutCtrConnectionsAccepted)
    STATSCOUNTER_DEF(ctrConnectionsClosed, mutCtrConnectionsClosed)
    STATSCOUNTER_DEF(ctrProtocolErrors, mutCtrProtocolErrors)
    STATSCOUNTER_DEF(ctrBatchesReceived, mutCtrBatchesReceived)
    STATSCOUNTER_DEF(ctrBatchesAcked, mutCtrBatchesAcked)
    STATSCOUNTER_DEF(ctrEventsReceived, mutCtrEventsReceived)
    STATSCOUNTER_DEF(ctrEventsSubmitted, mutCtrEventsSubmitted)
    STATSCOUNTER_DEF(ctrEventsFailed, mutCtrEventsFailed)
    STATSCOUNTER_DEF(ctrCompressedFrames, mutCtrCompressedFrames)
    STATSCOUNTER_DEF(ctrJsonDecodeFailures, mutCtrJsonDecodeFailures)
    STATSCOUNTER_DEF(ctrAckFailures, mutCtrAckFailures)
    STATSCOUNTER_DEF(ctrWindowsRejected, mutCtrWindowsRejected)
    STATSCOUNTER_DEF(ctrFramesRejected, mutCtrFramesRejected)
    STATSCOUNTER_DEF(ctrCompressedRejected, mutCtrCompressedRejected)
    STATSCOUNTER_DEF(ctrConnectionsActive, mutCtrConnectionsActive)
    STATSCOUNTER_DEF(ctrConnectionsRejected, mutCtrConnectionsRejected)
    STATSCOUNTER_DEF(ctrStarvationProtect, mutCtrStarvationProtect)
    STATSCOUNTER_DEF(ctrResourceBytes, mutCtrResourceBytes)
    STATSCOUNTER_DEF(ctrResourceRejected, mutCtrResourceRejected)
    STATSCOUNTER_DEF(ctrSessionsTimedOut, mutCtrSessionsTimedOut)
} statsCounter;

#include "im-helper.h"

static inline void std_checkRuleset_genErrMsg(__attribute__((unused)) modConfData_t *modConf, instanceConf_t *inst) {
    LogError(0, NO_ERRCODE, "imbeats: ruleset '%s' for port '%s' not found - using default ruleset instead",
             inst->pszBindRuleset, inst->port);
}

static rsRetVal createInstance(instanceConf_t **const pinst);
static rsRetVal buildListeners(instanceConf_t *inst);
static rsRetVal destroyInstanceRuntime(instanceConf_t *inst);
static void destroySession(session_t *sess);
static void sessionSetCloseReason(session_t *const sess, const int logClass, const char *const fmt, ...)
    __attribute__((format(printf, 3, 4)));
static void shutdownSessionSocket(session_t *sess);
static void *listenerThread(void *arg);
static void *workerThread(void *arg);

static int instanceIsShuttingDown(instanceConf_t *const inst) {
    int shuttingDown;

    pthread_mutex_lock(&inst->mutSessions);
    shuttingDown = inst->shuttingDown;
    pthread_mutex_unlock(&inst->mutSessions);
    return shuttingDown;
}

static void setInstanceShuttingDown(instanceConf_t *const inst) {
    pthread_mutex_lock(&inst->mutSessions);
    inst->shuttingDown = 1;
    pthread_mutex_unlock(&inst->mutSessions);
}

static void clearInstanceShuttingDown(instanceConf_t *const inst) {
    pthread_mutex_lock(&inst->mutSessions);
    inst->shuttingDown = 0;
    pthread_mutex_unlock(&inst->mutSessions);
}

static uint64_t monotonicMs(void) {
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

static rsRetVal reserveInstanceBytes(void *const ctx, const size_t amount) {
    instanceConf_t *const inst = (instanceConf_t *)ctx;
    rsRetVal iRet = RS_RET_OK;

    if (amount == 0) {
        return RS_RET_OK;
    }
    pthread_mutex_lock(&inst->mutSessions);
    if (amount > inst->maxInFlightBytes || inst->inFlightBytes > inst->maxInFlightBytes - amount) {
        iRet = RS_RET_OUT_OF_MEMORY;
    } else {
        inst->inFlightBytes += amount;
        STATSCOUNTER_ADD(statsCounter.ctrResourceBytes, statsCounter.mutCtrResourceBytes, amount);
    }
    pthread_mutex_unlock(&inst->mutSessions);
    if (iRet != RS_RET_OK) {
        STATSCOUNTER_INC(statsCounter.ctrResourceRejected, statsCounter.mutCtrResourceRejected);
    }
    return iRet;
}

static void releaseInstanceBytes(void *const ctx, const size_t amount) {
    instanceConf_t *const inst = (instanceConf_t *)ctx;

    if (amount == 0) {
        return;
    }
    pthread_mutex_lock(&inst->mutSessions);
    assert(inst->inFlightBytes >= amount);
    inst->inFlightBytes -= amount;
    STATSCOUNTER_ADD(statsCounter.ctrResourceBytes, statsCounter.mutCtrResourceBytes, (uint64_t)(-(int64_t)amount));
    pthread_mutex_unlock(&inst->mutSessions);
}

static rsRetVal validateTimeout(const char *const name, const int64_t value, unsigned *const target) {
    if (value < 0 || (uint64_t)value > UINT_MAX) {
        LogError(0, RS_RET_PARAM_ERROR, "imbeats: invalid value for '%s' parameter given is %lld, valid range is 0..%u",
                 name, (long long)value, UINT_MAX);
        return RS_RET_PARAM_ERROR;
    }
    *target = (unsigned)value;
    return RS_RET_OK;
}

static rsRetVal validateUInt32Limit(const char *const name,
                                    const int64_t value,
                                    const uint32_t max,
                                    uint32_t *const target) {
    if (value < 1 || value > max) {
        LogError(0, RS_RET_PARAM_ERROR, "imbeats: invalid value for '%s' parameter given is %lld, valid range is 1..%u",
                 name, (long long)value, max);
        return RS_RET_PARAM_ERROR;
    }
    *target = (uint32_t)value;
    return RS_RET_OK;
}

static rsRetVal validateSizeLimit(const char *const name, const int64_t value, const size_t max, size_t *const target) {
    if (value < 1 || (uint64_t)value > max) {
        LogError(0, RS_RET_PARAM_ERROR,
                 "imbeats: invalid value for '%s' parameter given is %lld, valid range is 1..%zu", name,
                 (long long)value, max);
        return RS_RET_PARAM_ERROR;
    }
    *target = (size_t)value;
    return RS_RET_OK;
}

static unsigned normalizeMaxSessions(const int64_t value) {
    assert(value > 0);
    if (value > (int64_t)UINT_MAX) {
        LogMsg(0, RS_RET_OK_WARN, LOG_WARNING,
               "imbeats: maxSessions value %" PRId64 " exceeds UINT_MAX (%u) - capped at UINT_MAX", value, UINT_MAX);
        return UINT_MAX;
    }
    return (unsigned)value;
}

static rsRetVal setCnfString(uchar **const target, es_str_t *const value) {
    *target = (uchar *)es_str2cstr(value, NULL);
    return (*target == NULL) ? RS_RET_OUT_OF_MEMORY : RS_RET_OK;
}

static rsRetVal setCnfCString(char **const target, es_str_t *const value) {
    *target = es_str2cstr(value, NULL);
    return (*target == NULL) ? RS_RET_OUT_OF_MEMORY : RS_RET_OK;
}

static rsRetVal createPortProp(struct sockaddr_storage *addr, prop_t **const ppProp) {
    uint16_t port = 0;
    char portbuf[8];
    DEFiRet;

    if (addr->ss_family == AF_INET) {
        port = ntohs(((struct sockaddr_in *)addr)->sin_port);
    } else if (addr->ss_family == AF_INET6) {
        port = ntohs(((struct sockaddr_in6 *)addr)->sin6_port);
    }
    snprintf(portbuf, sizeof(portbuf), "%u", port);
    CHKiRet(prop.Construct(ppProp));
    CHKiRet(prop.SetString(*ppProp, (uchar *)portbuf, strlen(portbuf)));
    CHKiRet(prop.ConstructFinalize(*ppProp));

finalize_it:
    RETiRet;
}

static rsRetVal createIPProp(struct sockaddr_storage *addr, prop_t **const ppProp) {
    char ipbuf[INET6_ADDRSTRLEN];
    const void *rawAddr = NULL;
    DEFiRet;

    ipbuf[0] = '\0';
    if (addr->ss_family == AF_INET) {
        rawAddr = &((struct sockaddr_in *)addr)->sin_addr;
    } else if (addr->ss_family == AF_INET6) {
        rawAddr = &((struct sockaddr_in6 *)addr)->sin6_addr;
    }
    if (rawAddr != NULL && inet_ntop(addr->ss_family, rawAddr, ipbuf, sizeof(ipbuf)) == NULL) {
        ipbuf[0] = '\0';
    }

    CHKiRet(prop.Construct(ppProp));
    CHKiRet(prop.SetString(*ppProp, (uchar *)ipbuf, strlen(ipbuf)));
    CHKiRet(prop.ConstructFinalize(*ppProp));

finalize_it:
    RETiRet;
}

static rsRetVal addListener(void *usr, netstrm_t *pStrm) {
    instanceConf_t *const inst = (instanceConf_t *)usr;
    int sock = -1;
    netstrm_t **new_listeners = NULL;
    int *new_socks = NULL;
    DEFiRet;

    assert(inst != NULL);
    assert(pStrm != NULL);

    if (inst->listener_count == inst->listener_cap) {
        size_t new_cap = (inst->listener_cap == 0) ? 4 : inst->listener_cap * 2;
        if (new_cap < inst->listener_cap || new_cap > SIZE_MAX / sizeof(netstrm_t *) ||
            new_cap > SIZE_MAX / sizeof(int)) {
            return RS_RET_OUT_OF_MEMORY;
        }
        CHKmalloc(new_listeners = malloc(new_cap * sizeof(netstrm_t *)));
        CHKmalloc(new_socks = malloc(new_cap * sizeof(int)));
        if (inst->listener_count > 0) {
            memcpy(new_listeners, inst->listeners, inst->listener_count * sizeof(netstrm_t *));
            memcpy(new_socks, inst->listener_socks, inst->listener_count * sizeof(int));
        }
        free(inst->listeners);
        free(inst->listener_socks);
        inst->listeners = new_listeners;
        inst->listener_socks = new_socks;
        inst->listener_cap = new_cap;
        new_listeners = NULL;
        new_socks = NULL;
    }

    CHKiRet(netstrm.GetSock(pStrm, &sock));
    inst->listeners[inst->listener_count] = pStrm;
    inst->listener_socks[inst->listener_count] = sock;
    ++inst->listener_count;

finalize_it:
    free(new_listeners);
    free(new_socks);
    RETiRet;
}

static rsRetVal configureNetstrms(instanceConf_t *const inst) {
    DEFiRet;
    assert(inst != NULL);

    CHKiRet(netstrms.Construct(&inst->pNS));
    if (inst->pszStrmDrvrName != NULL) CHKiRet(netstrms.SetDrvrName(inst->pNS, inst->pszStrmDrvrName));
    CHKiRet(netstrms.SetDrvrMode(inst->pNS, inst->iStrmDrvrMode));
    CHKiRet(netstrms.SetDrvrCheckExtendedKeyUsage(inst->pNS, inst->iStrmDrvrExtendedCertCheck));
    CHKiRet(netstrms.SetDrvrPrioritizeSAN(inst->pNS, inst->iStrmDrvrSANPreference));
    CHKiRet(netstrms.SetDrvrTlsVerifyDepth(inst->pNS, inst->iStrmTlsVerifyDepth));
    CHKiRet(netstrms.SetDrvrTlsRevocationCheck(inst->pNS, inst->iStrmTlsRevocationCheck));
    if (inst->pszStrmDrvrAuthMode != NULL) CHKiRet(netstrms.SetDrvrAuthMode(inst->pNS, inst->pszStrmDrvrAuthMode));
    CHKiRet(netstrms.SetDrvrPermitExpiredCerts(inst->pNS, inst->pszStrmDrvrPermitExpiredCerts));
    CHKiRet(netstrms.SetDrvrTlsCAFile(inst->pNS, inst->pszStrmDrvrCAFile));
    CHKiRet(netstrms.SetDrvrTlsCRLFile(inst->pNS, inst->pszStrmDrvrCRLFile));
    CHKiRet(netstrms.SetDrvrTlsKeyFile(inst->pNS, inst->pszStrmDrvrKeyFile));
    CHKiRet(netstrms.SetDrvrTlsCertFile(inst->pNS, inst->pszStrmDrvrCertFile));
    if (inst->pPermPeersRoot != NULL) CHKiRet(netstrms.SetDrvrPermPeers(inst->pNS, inst->pPermPeersRoot));
    if (inst->gnutlsPriorityString != NULL)
        CHKiRet(netstrms.SetDrvrGnutlsPriorityString(inst->pNS, inst->gnutlsPriorityString));
    CHKiRet(netstrms.ConstructFinalize(inst->pNS));

finalize_it:
    RETiRet;
}

static rsRetVal buildListeners(instanceConf_t *inst) {
    tcpLstnParams_t params;
    size_t i;
    DEFiRet;

    memset(&params, 0, sizeof(params));
    params.pszPort = inst->port;
    params.pszAddr = inst->address;
    params.pszLstnPortFileName = inst->pszLstnPortFileName;
    params.pszNetworkNamespace = inst->pszNetworkNamespace;

    CHKiRet(configureNetstrms(inst));
    CHKiRet(netstrm.LstnInit(inst->pNS, inst, addListener, 0, &params));
    if (inst->listener_count > 0) {
        CHKmalloc(inst->listener_descs = calloc(inst->listener_count, sizeof(*inst->listener_descs)));
        for (i = 0; i < inst->listener_count; ++i) {
            inst->listener_descs[i].type = IMBEATS_IO_LISTENER;
            inst->listener_descs[i].inst = inst;
            inst->listener_descs[i].listener_idx = i;
        }
    }

finalize_it:
    RETiRet;
}

static void sessionRecordReadStart(session_t *const sess) {
    const uint64_t now = monotonicMs();

    pthread_mutex_lock(&sess->inst->mutSessions);
    if (sess->readStartMs == 0) {
        sess->readStartMs = now;
    }
    pthread_mutex_unlock(&sess->inst->mutSessions);
}

static void sessionRecordProgress(session_t *const sess) {
    const uint64_t now = monotonicMs();

    pthread_mutex_lock(&sess->inst->mutSessions);
    sess->lastProgressMs = now;
    pthread_mutex_unlock(&sess->inst->mutSessions);
}

static void sessionRecordFrameComplete(session_t *const sess) {
    pthread_mutex_lock(&sess->inst->mutSessions);
    sess->readStartMs = 0;
    pthread_mutex_unlock(&sess->inst->mutSessions);
}

static void sessionRecordWindowStart(session_t *const sess) {
    const uint64_t now = monotonicMs();

    pthread_mutex_lock(&sess->inst->mutSessions);
    sess->windowStartMs = now;
    pthread_mutex_unlock(&sess->inst->mutSessions);
}

static void sessionRecordWindowComplete(session_t *const sess) {
    pthread_mutex_lock(&sess->inst->mutSessions);
    sess->windowStartMs = 0;
    sess->timeoutsSuspended = 1;
    pthread_mutex_unlock(&sess->inst->mutSessions);
}

static void sessionResumeTimeouts(session_t *const sess) {
    pthread_mutex_lock(&sess->inst->mutSessions);
    sess->lastProgressMs = monotonicMs();
    sess->timeoutsSuspended = 0;
    pthread_mutex_unlock(&sess->inst->mutSessions);
}

static rsRetVal sessionReadStep(session_t *const sess, unsigned char *const buf, const size_t len);
static void sessionSetBufferCloseReason(session_t *const sess,
                                        const rsRetVal bufferRet,
                                        const char *const what,
                                        const size_t amount);

/* Allocate the first part of a frame payload. Only a bounded first chunk is
 * charged to the instance budget here; sessionReadPayload() grows buffer and
 * charge as data arrives. Charging the full announced length up front let a
 * peer reserve the whole maxInFlightBytes budget with a few length fields and
 * no payload, blocking every other sender until frameTimeout.
 */
static rsRetVal sessionAllocatePayload(session_t *const sess, const size_t payloadLen) {
    rsRetVal iRet;

    if (payloadLen == SIZE_MAX) {
        return RS_RET_INVALID_VALUE;
    }
    const size_t firstLen = (payloadLen < IMBEATS_PAYLOAD_INITIAL_CHUNK) ? payloadLen : IMBEATS_PAYLOAD_INITIAL_CHUNK;
    const size_t allocLen = firstLen + 1;
    iRet = reserveInstanceBytes(sess->inst, allocLen);
    if (iRet != RS_RET_OK) {
        return iRet;
    }
    sess->payload = malloc(allocLen);
    if (sess->payload == NULL) {
        releaseInstanceBytes(sess->inst, allocLen);
        return RS_RET_OUT_OF_MEMORY;
    }
    sess->payload_alloc_len = allocLen;
    sess->payload_filled = 0;
    sess->payload[firstLen] = '\0';
    return RS_RET_OK;
}

/* Grow the payload buffer once everything allocated so far has been received:
 * double it, capped at the announced payload length, and charge only the
 * increment to the instance budget. Must not be called while a read into the
 * current buffer is pending (sess->io_buf set), because realloc() may move it.
 */
static rsRetVal sessionGrowPayload(session_t *const sess) {
    const size_t cap = sess->payload_alloc_len - 1;
    size_t newCap;
    unsigned char *newBuf;
    rsRetVal iRet;

    assert(sess->io_buf == NULL);
    assert(cap < sess->payload_len);
    newCap = (cap > sess->payload_len / 2) ? sess->payload_len : cap * 2;
    iRet = reserveInstanceBytes(sess->inst, newCap - cap);
    if (iRet != RS_RET_OK) {
        return iRet;
    }
    newBuf = realloc(sess->payload, newCap + 1);
    if (newBuf == NULL) {
        releaseInstanceBytes(sess->inst, newCap - cap);
        return RS_RET_OUT_OF_MEMORY;
    }
    sess->payload = newBuf;
    sess->payload_alloc_len = newCap + 1;
    return RS_RET_OK;
}

/* Read the whole frame payload (sess->payload_len bytes), growing the buffer as
 * data arrives. Returns RS_RET_RETRY while more data is needed. */
static rsRetVal sessionReadPayload(session_t *const sess) {
    rsRetVal iRet;

    for (;;) {
        const size_t cap = sess->payload_alloc_len - 1;
        if (sess->payload_filled < cap) {
            iRet = sessionReadStep(sess, sess->payload + sess->payload_filled, cap - sess->payload_filled);
            if (iRet != RS_RET_OK) {
                return iRet;
            }
            sess->payload_filled = cap;
        }
        if (sess->payload_filled >= sess->payload_len) {
            break;
        }
        iRet = sessionGrowPayload(sess);
        if (iRet != RS_RET_OK) {
            sessionSetBufferCloseReason(sess, iRet, "the frame payload", 0);
            return iRet;
        }
    }
    sess->payload[sess->payload_len] = '\0';
    return RS_RET_OK;
}

static void sessionFreePayload(session_t *const sess) {
    if (sess->payload != NULL) {
        free(sess->payload);
        sess->payload = NULL;
    }
    if (sess->payload_alloc_len != 0) {
        releaseInstanceBytes(sess->inst, sess->payload_alloc_len);
        sess->payload_alloc_len = 0;
    }
    sess->payload_len = 0;
    sess->payload_filled = 0;
}

static rsRetVal parseJsonEvent(const struct lj_event_s *const event, struct fjson_object **const parsed) {
    struct json_tokener *tok = NULL;
    struct fjson_object *json = NULL;
    rsRetVal iRet = RS_RET_OK;
    size_t parseEnd;

    assert(event != NULL);
    assert(parsed != NULL);
    *parsed = NULL;

    CHKmalloc(tok = json_tokener_new());
    json = json_tokener_parse_ex(tok, (const char *)event->payload, event->payload_len);
    parseEnd = (size_t)tok->char_offset;
    while (parseEnd < event->payload_len && isspace((unsigned char)event->payload[parseEnd])) {
        ++parseEnd;
    }
    if (tok->err != fjson_tokener_success || json == NULL || !fjson_object_is_type(json, fjson_type_object) ||
        parseEnd != event->payload_len) {
        ABORT_FINALIZE(RS_RET_INVALID_VALUE);
    }
    *parsed = json;
    json = NULL;

finalize_it:
    if (tok != NULL) {
        json_tokener_free(tok);
    }
    if (json != NULL) {
        fjson_object_put(json);
    }
    RETiRet;
}

static rsRetVal submitEvent(session_t *const sess, const struct lj_event_s *const event) {
    smsg_t *pMsg = NULL;
    struct fjson_object *json = NULL;
    struct fjson_object *meta = NULL;
    rsRetVal iRet = RS_RET_OK;
    char portbuf[16];

    assert(sess != NULL);
    assert(event != NULL);

    iRet = parseJsonEvent(event, &json);
    if (iRet == RS_RET_INVALID_VALUE) {
        STATSCOUNTER_INC(statsCounter.ctrJsonDecodeFailures, statsCounter.mutCtrJsonDecodeFailures);
    }
    CHKiRet(iRet);

    CHKiRet(msgConstruct(&pMsg));
    MsgSetFlowControlType(pMsg, eFLOWCTL_LIGHT_DELAY);
    MsgSetInputName(pMsg, (sess->inst->pInputName != NULL) ? sess->inst->pInputName : pInputName);
    MsgSetRawMsg(pMsg, (const char *)event->payload, event->payload_len);
    {
        /* A per-input maxMessageSize may only lower the global limit. If the input has its own limit
         * or oversizemsg.* overrides, the oversize event is handled here: it is reported and logged
         * as configured for the input and the raw message text is cut (like the core's truncate
         * mode). The parsed JSON fields below stay complete. Otherwise the core handles it. */
        const instanceConf_t *const oinst = sess->inst;
        size_t lim = (size_t)glblGetMaxLine(runConf);
        if (oinst->max_message_size > 0 && oinst->max_message_size < lim) lim = oinst->max_message_size;
        if ((oinst->max_message_size > 0 || oversizeOptsActive(&oinst->oversize)) && event->payload_len > lim) {
            if (oversizeOptsReport(&oinst->oversize, glblReportOversizeMessage(runConf))) {
                LogMsg(0, RS_RET_OVERSIZE_MSG, LOG_WARNING,
                       "imbeats: message too long (%zu) with configured size %zu, begin of message is: %.*s",
                       event->payload_len, lim, (int)(event->payload_len < 80 ? event->payload_len : 80),
                       (const char *)event->payload);
            }
            writeOversizeMessageLogOpts(&oinst->oversize, pMsg);
            MsgSetRawMsg(pMsg, (const char *)event->payload, lim);
        }
    }
    MsgSetMSGoffs(pMsg, 0);
    if (sess->fromHostFQDN != NULL) {
        if (sess->fromHost != NULL) {
            MsgSetRcvFrom(pMsg, sess->fromHost);
        }
        MsgSetHOSTNAME(pMsg, sess->fromHostFQDN, ustrlen(sess->fromHostFQDN));
    }
    if (sess->fromHostIP != NULL) {
        CHKiRet(MsgSetRcvFromIP(pMsg, sess->fromHostIP));
    }
    if (sess->fromHostPort != NULL) {
        CHKiRet(MsgSetRcvFromPort(pMsg, sess->fromHostPort));
    }
    if (sess->inst->pBindRuleset != NULL) {
        MsgSetRuleset(pMsg, sess->inst->pBindRuleset);
    }

    /* TODO: representation mode is intentionally Elasticsearch-oriented for v1.
     * Revisit later whether this should be configurable (for example $! vs $!beats).
     */
    /* The module attaches its own data below $!metadata!imbeats. A client
     * "metadata" member that is not an object (string, number, array, null,
     * bool) would make that attach fail after earlier events of the window
     * were already submitted, so the sender would never get an ACK. Replace
     * such a member with an empty object; the original text stays available
     * in msg/rawmsg. */
    {
        struct fjson_object *clientMeta = NULL;
        if (fjson_object_object_get_ex(json, "metadata", &clientMeta) &&
            !fjson_object_is_type(clientMeta, fjson_type_object)) {
            struct fjson_object *emptyMeta;
            CHKmalloc(emptyMeta = json_object_new_object());
            fjson_object_object_add(json, "metadata", emptyMeta);
        }
    }
    iRet = msgAddJSON(pMsg, (uchar *)"!", json, 0, 0);
    json = NULL;
    CHKiRet(iRet);

    CHKmalloc(meta = json_object_new_object());
    fjson_object_object_add(meta, "protocol", json_object_new_string("lumberjack-v2"));
    fjson_object_object_add(meta, "sequence", json_object_new_int64(event->seq));
    fjson_object_object_add(meta, "tls_enabled", json_object_new_boolean(sess->inst->iStrmDrvrMode != 0));
    if (sess->fromHostFQDN != NULL) {
        fjson_object_object_add(meta, "peer_hostname", json_object_new_string((char *)sess->fromHostFQDN));
    }
    if (sess->fromHostIPStr != NULL) {
        fjson_object_object_add(meta, "peer_ip", json_object_new_string(sess->fromHostIPStr));
    }
    if (sess->fromHostPortStr != NULL) {
        snprintf(portbuf, sizeof(portbuf), "%s", sess->fromHostPortStr);
        fjson_object_object_add(meta, "peer_port", json_object_new_string(portbuf));
    }
    iRet = msgAddJSON(pMsg, (uchar *)"!metadata!imbeats", meta, 1, 0);
    meta = NULL;
    CHKiRet(iRet);

    CHKiRet(submitMsg2(pMsg));
    STATSCOUNTER_INC(statsCounter.ctrEventsSubmitted, statsCounter.mutCtrEventsSubmitted);

finalize_it:
    if (iRet != RS_RET_OK) {
        STATSCOUNTER_INC(statsCounter.ctrEventsFailed, statsCounter.mutCtrEventsFailed);
        if (pMsg != NULL) {
            msgDestruct(&pMsg);
        }
    }
    if (json != NULL) {
        fjson_object_put(json);
    }
    if (meta != NULL) {
        fjson_object_put(meta);
    }
    RETiRet;
}

static rsRetVal sessionReadStep(session_t *const sess, unsigned char *const buf, const size_t len) {
    int oserr = 0;
    rsRetVal iRet;

    assert(sess != NULL);
    assert(buf != NULL);
    if (sess->io_buf == NULL) {
        sess->io_buf = buf;
        sess->io_need = len;
        sess->io_off = 0;
        /* An idle connection waiting for the next window header is governed by
         * idleTimeout only. frameTimeout starts with the first received byte,
         * otherwise legitimate quiet peers are disconnected after frameTimeout. */
        if (sess->state != IMBEATS_ST_READ_WINDOW_HDR) {
            sessionRecordReadStart(sess);
        }
    }
    while (sess->io_off < sess->io_need) {
        ssize_t need = (ssize_t)(sess->io_need - sess->io_off);
        unsigned nextIODirection = NSDSEL_RD;
        iRet = netstrm.Rcv(sess->pStrm, sess->io_buf + sess->io_off, &need, &oserr, &nextIODirection);
        if (iRet == RS_RET_OK) {
            if (need <= 0) {
                sess->ioDirection = NSDSEL_RD;
                return RS_RET_RETRY;
            }
            if (sess->state == IMBEATS_ST_READ_WINDOW_HDR && sess->io_off == 0) {
                sessionRecordReadStart(sess);
            }
            sess->io_off += (size_t)need;
            sessionRecordProgress(sess);
        } else if (iRet == RS_RET_RETRY) {
            sess->ioDirection = nextIODirection;
            return RS_RET_RETRY;
        } else {
            if (iRet != RS_RET_CLOSED) {
                sessionSetCloseReason(sess, IMBEATS_LOG_ERROR, "network read error");
            }
            return iRet;
        }
    }
    sess->io_buf = NULL;
    sess->io_need = 0;
    sess->io_off = 0;
    return RS_RET_OK;
}

static rsRetVal sessionValidateBatch(session_t *const sess) {
    size_t idx;

    assert(sess != NULL);
    /* Validate the complete batch before submitting its first event. Parsing
     * again during submission is intentional: retaining every parsed tree
     * here would bypass the raw-payload memory budget, while submitting during
     * validation would partially accept a batch whose later event is invalid.
     */
    for (idx = 0; idx < sess->batch.count; ++idx) {
        struct fjson_object *json = NULL;
        rsRetVal iRet;

        /* Sequence numbers restart at 1 in every window (Beats clients) or
         * continue from the last ACK (cumulative senders); see seqnum.h. */
        if (!imbeats_seq_is_expected(sess->lastAckedSeq, sess->batch.events[0].seq, idx, sess->batch.events[idx].seq)) {
            sessionSetCloseReason(sess, IMBEATS_LOG_PROTOCOL, "sequence number mismatch in window");
            return RS_RET_INVALID_VALUE;
        }
        iRet = parseJsonEvent(&sess->batch.events[idx], &json);
        if (json != NULL) {
            fjson_object_put(json);
        }
        if (iRet != RS_RET_OK) {
            if (iRet == RS_RET_INVALID_VALUE) {
                STATSCOUNTER_INC(statsCounter.ctrJsonDecodeFailures, statsCounter.mutCtrJsonDecodeFailures);
            }
            STATSCOUNTER_INC(statsCounter.ctrEventsFailed, statsCounter.mutCtrEventsFailed);
            sessionSetCloseReason(sess, IMBEATS_LOG_PROTOCOL, "event %zu of the window is not a valid JSON object",
                                  idx + 1);
            return iRet;
        }
    }
    STATSCOUNTER_ADD(statsCounter.ctrEventsReceived, statsCounter.mutCtrEventsReceived, sess->batch.count);
    return RS_RET_OK;
}

static void sessionPrepareAck(session_t *const sess) {
    uint32_t netseq;
    assert(sess != NULL);
    assert(sess->batch.count > 0);
    sess->pendingSeq = sess->batch.events[sess->batch.count - 1].seq;
    netseq = htonl(sess->pendingSeq);
    sess->ack[0] = LJ_VERSION_V2;
    sess->ack[1] = LJ_FRAME_ACK;
    memcpy(sess->ack + 2, &netseq, sizeof(netseq));
    sess->ack_off = 0;
    /* Start a fresh idle interval for the peer-controlled ACK write. This
     * bounds clients that stop reading without charging local submission time
     * against clients that remain responsive. */
    sessionResumeTimeouts(sess);
    sess->state = IMBEATS_ST_SEND_ACK;
}

static void sessionResetForNextBatch(session_t *const sess) {
    assert(sess != NULL);
    lj_batch_free(&sess->batch);
    sess->batchActive = 0;
    sess->submitIdx = 0;
    sess->pendingSeq = 0;
    sess->payload_len = 0;
    sess->ack_off = 0;
    /* The session has completed and acknowledged a batch. Drop any reason
     * recorded while that batch was processed so a later, unrelated close
     * cannot report it. */
    sess->closeReason[0] = '\0';
    sess->closeClass = IMBEATS_LOG_PROTOCOL; /* unused while closeReason is empty */
    sess->state = IMBEATS_ST_READ_WINDOW_HDR;
}

static int sessionExpiredLocked(const session_t *const sess, const uint64_t now) {
    const instanceConf_t *const inst = sess->inst;

    if (sess->timedOut || now == 0) {
        return sess->timedOut;
    }
    if (sess->timeoutsSuspended) {
        return IMBEATS_TMO_NONE;
    }
    if (inst->idleTimeout != 0 && sess->lastProgressMs != 0 && now >= sess->lastProgressMs &&
        now - sess->lastProgressMs >= (uint64_t)inst->idleTimeout * 1000u) {
        return IMBEATS_TMO_IDLE;
    }
    if (inst->frameTimeout != 0 && sess->readStartMs != 0 && now >= sess->readStartMs &&
        now - sess->readStartMs >= (uint64_t)inst->frameTimeout * 1000u) {
        return IMBEATS_TMO_FRAME;
    }
    if (inst->windowTimeout != 0 && sess->windowStartMs != 0 && now >= sess->windowStartMs &&
        now - sess->windowStartMs >= (uint64_t)inst->windowTimeout * 1000u) {
        return IMBEATS_TMO_WINDOW;
    }
    return 0;
}

/* These deadlines bound peer-controlled network waits. Once a complete frame
 * has arrived, maxCompressionRatio, maxDecompressedSize, maxInFlightBytes and
 * starvationProtection.maxReads bound local work. windowTimeout ends when the
 * complete batch enters submission. Expiring a batch while its events are
 * being submitted would instead create an ambiguous partial-submit state
 * without an ACK, so submission is intentionally not a timeout scope. A fresh
 * idleTimeout interval begins before ACK transmission to bound peers that stop
 * reading after their batch has been accepted.
 *
 * Time a session spends in the work queue waiting for a free worker is local
 * delay, not a peer-controlled wait, provided the peer had already acted when
 * the session was queued. That holds for epoll readiness (the peer sent data,
 * closed, or made room for the ACK) and for a starvation-protection yield
 * (the session was still making progress). For those hand-offs the queue time
 * is recorded in queuedReadyMs and sessionForgiveQueueWait() moves the
 * running deadline starts forward by the time waited before the worker checks
 * them. The poll fallback's accept and rearm paths queue sessions without
 * knowing whether input is available, so that queue time is not forgiven;
 * otherwise an idle peer could keep its deadlines alive while workers are
 * busy. The timeout scanner only inspects sessions that await network
 * readiness; on epoll builds those are never in the work queue, and a
 * yielded session is worker-owned on both paths. */

static int sessionCheckTimeout(session_t *const sess) {
    const uint64_t now = monotonicMs();
    int expired;

    pthread_mutex_lock(&sess->inst->mutSessions);
    expired = sessionExpiredLocked(sess, now);
    if (expired && !sess->timedOut) {
        sess->timedOut = expired;
        STATSCOUNTER_INC(statsCounter.ctrSessionsTimedOut, statsCounter.mutCtrSessionsTimedOut);
    }
    pthread_mutex_unlock(&sess->inst->mutSessions);
    return expired;
}

/* Must be called with mutSessions held. */
static void sessionMarkQueuedReadyLocked(session_t *const sess, const uint64_t now) {
    sess->queuedReadyMs = now;
}

static void sessionShiftDeadlineStart(uint64_t *const startMs, const uint64_t queuedMs, const uint64_t waitedMs) {
    /* Only starts recorded before the session was queued can have accrued
     * queue time; the result never exceeds the current time. */
    if (*startMs != 0 && *startMs <= queuedMs) {
        *startMs += waitedMs;
    }
}

/* Called by the worker right after dequeueing a session and before
 * sessionProcess() checks the deadlines. See the deadlines comment above. */
static void sessionForgiveQueueWait(session_t *const sess) {
    const uint64_t now = monotonicMs();

    pthread_mutex_lock(&sess->inst->mutSessions);
    if (sess->queuedReadyMs != 0 && now > sess->queuedReadyMs) {
        const uint64_t waited = now - sess->queuedReadyMs;
        sessionShiftDeadlineStart(&sess->lastProgressMs, sess->queuedReadyMs, waited);
        sessionShiftDeadlineStart(&sess->readStartMs, sess->queuedReadyMs, waited);
        sessionShiftDeadlineStart(&sess->windowStartMs, sess->queuedReadyMs, waited);
    }
    sess->queuedReadyMs = 0;
    pthread_mutex_unlock(&sess->inst->mutSessions);
}

static void shutdownExpiredSessions(instanceConf_t *const inst) {
    const uint64_t now = monotonicMs();
    session_t *sess;

    pthread_mutex_lock(&inst->mutSessions);
    for (sess = inst->sessions; sess != NULL; sess = sess->next) {
        const int expired = (!sess->done && sess->awaitingNetwork) ? sessionExpiredLocked(sess, now) : IMBEATS_TMO_NONE;
        if (expired) {
            if (!sess->timedOut) {
                sess->timedOut = expired;
                STATSCOUNTER_INC(statsCounter.ctrSessionsTimedOut, statsCounter.mutCtrSessionsTimedOut);
            }
            shutdownSessionSocket(sess);
        }
    }
    pthread_mutex_unlock(&inst->mutSessions);
}

static rsRetVal sessionSendAckStep(session_t *const sess) {
    rsRetVal iRet;
    assert(sess != NULL);
    while (sess->ack_off < sizeof(sess->ack)) {
        ssize_t to_send = (ssize_t)(sizeof(sess->ack) - sess->ack_off);
        iRet = netstrm.Send(sess->pStrm, sess->ack + sess->ack_off, &to_send);
        if (iRet != RS_RET_OK) {
            STATSCOUNTER_INC(statsCounter.ctrAckFailures, statsCounter.mutCtrAckFailures);
            /* RS_RET_RETRY only means the stream driver must do more I/O
             * before the ACK can be written. The session stays alive, so it
             * must not keep a close reason that would later be reported for
             * an unrelated close. */
            if (iRet != RS_RET_RETRY) {
                sessionSetCloseReason(sess, IMBEATS_LOG_ERROR, "failed to send acknowledgement");
            }
            return iRet;
        }
        if (to_send == 0) {
            sess->ioDirection = NSDSEL_WR;
            return RS_RET_RETRY;
        }
        sess->ack_off += (size_t)to_send;
    }
    sess->lastAckedSeq = sess->pendingSeq;
    STATSCOUNTER_INC(statsCounter.ctrBatchesAcked, statsCounter.mutCtrBatchesAcked);
    sessionResetForNextBatch(sess);
    return RS_RET_OK;
}

/* Record why a session is going to be closed. The text is built from
 * constants and numeric values only, never from peer-supplied strings. The
 * first reason recorded for a session wins. */
static void sessionSetCloseReason(session_t *const sess, const int logClass, const char *const fmt, ...) {
    va_list ap;

    if (sess->closeReason[0] != '\0') {
        return;
    }
    va_start(ap, fmt);
    vsnprintf(sess->closeReason, sizeof(sess->closeReason), fmt, ap);
    va_end(ap);
    sess->closeClass = logClass;
}

/* Read-only probe of the instance in-flight budget: would reserving `amount`
 * bytes be refused right now? reserveInstanceBytes() reports a fully used
 * configured budget as RS_RET_OUT_OF_MEMORY, so the return code alone cannot
 * tell a configured-limit rejection from a failed allocation. This repeats the
 * budget check without touching any accounting and is used for diagnostic
 * wording only, so a concurrent release in between is acceptable. */
static int instanceInFlightBudgetFull(instanceConf_t *const inst, const size_t amount) {
    int full;

    pthread_mutex_lock(&inst->mutSessions);
    full = (amount > inst->maxInFlightBytes || inst->inFlightBytes > inst->maxInFlightBytes - amount);
    pthread_mutex_unlock(&inst->mutSessions);
    return full;
}

/* Record the close reason for data that could not be buffered. `what` names
 * the data, `amount` is the number of bytes that had to be reserved, or 0 when
 * the caller cannot know it (the allocation happens inside a helper that grows
 * its own buffers); in that case the message names both possible causes
 * instead of guessing one. */
static void sessionSetBufferCloseReason(session_t *const sess,
                                        const rsRetVal bufferRet,
                                        const char *const what,
                                        const size_t amount) {
    instanceConf_t *const inst = sess->inst;

    if (bufferRet != RS_RET_OUT_OF_MEMORY) {
        sessionSetCloseReason(sess, IMBEATS_LOG_ERROR, "cannot buffer %s (error code %d)", what, (int)bufferRet);
    } else if (amount == 0) {
        sessionSetCloseReason(sess, IMBEATS_LOG_LIMIT,
                              "cannot buffer %s: maxInFlightBytes %zu reached or allocation failed", what,
                              inst->maxInFlightBytes);
    } else if (instanceInFlightBudgetFull(inst, amount)) {
        sessionSetCloseReason(sess, IMBEATS_LOG_LIMIT, "cannot buffer %s of %zu bytes: maxInFlightBytes %zu reached",
                              what, amount, inst->maxInFlightBytes);
    } else {
        sessionSetCloseReason(sess, IMBEATS_LOG_ERROR, "cannot buffer %s of %zu bytes: allocation failed", what,
                              amount);
    }
}

/* Time-based limiter shared by the session-close and max-sessions messages:
 * the first message of a class is logged, further ones within
 * IMBEATS_LOG_INTERVAL_MS are only counted. Returns 1 if the caller shall log
 * and stores the number of messages suppressed since the previous one. */
static int instanceLogAllowed(instanceConf_t *const inst, const int logClass, unsigned *const suppressed) {
    const uint64_t now = monotonicMs();
    int allowed = 0;

    pthread_mutex_lock(&inst->mutSessions);
    if (!inst->logSeen[logClass] || now == 0 || now < inst->logLastMs[logClass] ||
        now - inst->logLastMs[logClass] >= IMBEATS_LOG_INTERVAL_MS) {
        inst->logSeen[logClass] = 1;
        inst->logLastMs[logClass] = now;
        *suppressed = inst->logSuppressed[logClass];
        inst->logSuppressed[logClass] = 0;
        allowed = 1;
    } else if (inst->logSuppressed[logClass] < UINT_MAX) {
        ++inst->logSuppressed[logClass];
    }
    pthread_mutex_unlock(&inst->mutSessions);
    return allowed;
}

/* Explain why a session was closed for a reason other than a normal peer
 * close or shutdown. Rate limited per instance and reason class. */
static void sessionLogClose(session_t *const sess, const rsRetVal closeRet) {
    instanceConf_t *const inst = sess->inst;
    const char *reason = sess->closeReason;
    char tmoReason[IMBEATS_CLOSE_REASON_LEN];
    int logClass = sess->closeClass;
    int tmoKind;
    char tail[80] = "";
    char localPort[16];
    unsigned suppressed = 0;

    /* name the actual local port: the configured one may be "0" (dynamic) */
    snprintf(localPort, sizeof(localPort), "%s", (const char *)inst->port);
    if (sess->sock >= 0) {
        struct sockaddr_storage la;
        socklen_t lalen = sizeof(la);
        memset(&la, 0, sizeof(la));
        if (getsockname(sess->sock, (struct sockaddr *)&la, &lalen) == 0 && lalen >= sizeof(la.ss_family)) {
            if (la.ss_family == AF_INET) {
                snprintf(localPort, sizeof(localPort), "%u", (unsigned)ntohs(((struct sockaddr_in *)&la)->sin_port));
            } else if (la.ss_family == AF_INET6) {
                snprintf(localPort, sizeof(localPort), "%u", (unsigned)ntohs(((struct sockaddr_in6 *)&la)->sin6_port));
            }
        }
    }

    pthread_mutex_lock(&inst->mutSessions);
    tmoKind = sess->timedOut;
    pthread_mutex_unlock(&inst->mutSessions);

    if (tmoKind != IMBEATS_TMO_NONE) {
        logClass = IMBEATS_LOG_TIMEOUT;
        switch (tmoKind) {
            case IMBEATS_TMO_IDLE:
                snprintf(tmoReason, sizeof(tmoReason),
                         "idle timeout (idleTimeout %u s), raise idleTimeout on this input or set 0 to disable",
                         inst->idleTimeout);
                break;
            case IMBEATS_TMO_FRAME:
                snprintf(tmoReason, sizeof(tmoReason), "frame timeout (frameTimeout %u s)", inst->frameTimeout);
                break;
            default:
                snprintf(tmoReason, sizeof(tmoReason), "window timeout (windowTimeout %u s)", inst->windowTimeout);
                break;
        }
        reason = tmoReason;
    } else if (reason[0] == '\0') {
        if (closeRet == RS_RET_OK || closeRet == RS_RET_CLOSED) {
            return; /* normal peer close or shutdown */
        }
        reason = "internal error";
        logClass = IMBEATS_LOG_ERROR;
    }

    if (!instanceLogAllowed(inst, logClass, &suppressed)) {
        return;
    }
    if (suppressed != 0) {
        snprintf(tail, sizeof(tail), " (%u similar messages suppressed since the last report)", suppressed);
    }
    LogError(0, (closeRet == RS_RET_OK) ? RS_RET_CLOSED : closeRet,
             "imbeats: closing session from %s:%s on port %s%s%s%s: %s%s",
             (sess->fromHostIPStr != NULL) ? sess->fromHostIPStr : "?",
             (sess->fromHostPortStr != NULL) ? sess->fromHostPortStr : "?", localPort,
             (inst->pszInputName != NULL) ? " (input name '" : "",
             (inst->pszInputName != NULL) ? (const char *)inst->pszInputName : "",
             (inst->pszInputName != NULL) ? "')" : "", reason, tail);
}

static rsRetVal sessionAllocatePayloadLogged(session_t *const sess) {
    const size_t payloadLen = sess->payload_len;
    const rsRetVal iRet = sessionAllocatePayload(sess, payloadLen);

    if (iRet != RS_RET_OK) {
        const size_t firstLen =
            (payloadLen < IMBEATS_PAYLOAD_INITIAL_CHUNK) ? payloadLen : IMBEATS_PAYLOAD_INITIAL_CHUNK;
        sessionSetBufferCloseReason(sess, iRet, "the frame payload", (payloadLen == SIZE_MAX) ? 0 : firstLen + 1);
    }
    return iRet;
}

static rsRetVal sessionProcess(session_t *const sess) {
    uint32_t net32;
    unsigned reads = 0;
    DEFiRet;

    assert(sess != NULL);
    if (sessionCheckTimeout(sess)) {
        ABORT_FINALIZE(RS_RET_CLOSED);
    }
    while (glbl.GetGlobalInputTermState() == 0 && !instanceIsShuttingDown(sess->inst)) {
        if (sess->inst->starvationMaxReads != 0 && reads >= sess->inst->starvationMaxReads) {
            STATSCOUNTER_INC(statsCounter.ctrStarvationProtect, statsCounter.mutCtrStarvationProtect);
            return RS_RET_OK;
        }

        switch (sess->state) {
            case IMBEATS_ST_READ_WINDOW_HDR:
                iRet = sessionReadStep(sess, sess->fixed, 2);
                if (iRet == RS_RET_RETRY) return iRet;
                CHKiRet(iRet);
                ++reads;
                if (sess->fixed[0] != LJ_VERSION_V2 || sess->fixed[1] != LJ_FRAME_WINDOW) {
                    sessionSetCloseReason(sess, IMBEATS_LOG_PROTOCOL, "invalid frame type, expected a window frame");
                    ABORT_FINALIZE(RS_RET_INVALID_VALUE);
                }
                sess->state = IMBEATS_ST_READ_WINDOW_SIZE;
                break;
            case IMBEATS_ST_READ_WINDOW_SIZE:
                iRet = sessionReadStep(sess, sess->fixed, 4);
                if (iRet == RS_RET_RETRY) return iRet;
                CHKiRet(iRet);
                ++reads;
                memcpy(&net32, sess->fixed, sizeof(net32));
                net32 = ntohl(net32);
                iRet = lj_parse_window_header((const unsigned char[]){LJ_VERSION_V2, LJ_FRAME_WINDOW}, net32);
                if (iRet != RS_RET_OK) {
                    sessionSetCloseReason(sess, IMBEATS_LOG_PROTOCOL, "invalid window size %u", (unsigned)net32);
                }
                CHKiRet(iRet);
                if (net32 > sess->inst->maxWindowSize) {
                    STATSCOUNTER_INC(statsCounter.ctrWindowsRejected, statsCounter.mutCtrWindowsRejected);
                    sessionSetCloseReason(
                        sess, IMBEATS_LOG_LIMIT,
                        "window size %u exceeds maxWindowSize %u"
                        " (raise maxWindowSize to at least %u, up to %u, or lower the sender batch size)",
                        (unsigned)net32, (unsigned)sess->inst->maxWindowSize, (unsigned)net32,
                        (unsigned)IMBEATS_MAX_WINDOW_SIZE_LIMIT);
                    ABORT_FINALIZE(RS_RET_INVALID_VALUE);
                }
                iRet = lj_batch_alloc(&sess->batch, net32, sess->inst->maxWindowSize, sess->inst->maxBatchBytes,
                                      reserveInstanceBytes, releaseInstanceBytes, sess->inst);
                if (iRet != RS_RET_OK) {
                    /* lj_batch_alloc() only validates the window parameters,
                     * it does not allocate or charge anything yet */
                    sessionSetCloseReason(sess, IMBEATS_LOG_ERROR,
                                          "cannot prepare the window of %u events (error code %d)", (unsigned)net32,
                                          (int)iRet);
                }
                CHKiRet(iRet);
                sess->batchActive = 1;
                sessionRecordWindowStart(sess);
                sessionRecordFrameComplete(sess);
                STATSCOUNTER_INC(statsCounter.ctrBatchesReceived, statsCounter.mutCtrBatchesReceived);
                sess->state = IMBEATS_ST_READ_FRAME_HDR;
                break;
            case IMBEATS_ST_READ_FRAME_HDR:
                iRet = sessionReadStep(sess, sess->fixed, 2);
                if (iRet == RS_RET_RETRY) return iRet;
                CHKiRet(iRet);
                ++reads;
                if (sess->fixed[0] != LJ_VERSION_V2) {
                    sessionSetCloseReason(sess, IMBEATS_LOG_PROTOCOL, "unsupported protocol version in frame header");
                    ABORT_FINALIZE(RS_RET_INVALID_VALUE);
                }
                if (sess->fixed[1] == LJ_FRAME_JSON) {
                    sess->state = IMBEATS_ST_READ_JSON_SEQ;
                } else if (sess->fixed[1] == LJ_FRAME_COMPRESSED) {
                    STATSCOUNTER_INC(statsCounter.ctrCompressedFrames, statsCounter.mutCtrCompressedFrames);
                    sess->state = IMBEATS_ST_READ_COMP_LEN;
                } else {
                    sessionSetCloseReason(sess, IMBEATS_LOG_PROTOCOL, "invalid frame type");
                    ABORT_FINALIZE(RS_RET_INVALID_VALUE);
                }
                break;
            case IMBEATS_ST_READ_JSON_SEQ:
                iRet = sessionReadStep(sess, sess->fixed, 4);
                if (iRet == RS_RET_RETRY) return iRet;
                CHKiRet(iRet);
                ++reads;
                memcpy(&net32, sess->fixed, sizeof(net32));
                sess->pendingSeq = ntohl(net32);
                sess->state = IMBEATS_ST_READ_JSON_LEN;
                break;
            case IMBEATS_ST_READ_JSON_LEN:
                iRet = sessionReadStep(sess, sess->fixed, 4);
                if (iRet == RS_RET_RETRY) return iRet;
                CHKiRet(iRet);
                ++reads;
                memcpy(&net32, sess->fixed, sizeof(net32));
                sess->payload_len = ntohl(net32);
                if (sess->payload_len == 0 || sess->payload_len > sess->inst->maxFrameSize) {
                    STATSCOUNTER_INC(statsCounter.ctrFramesRejected, statsCounter.mutCtrFramesRejected);
                    sessionSetCloseReason(sess, IMBEATS_LOG_LIMIT,
                                          "JSON frame size %zu is zero or exceeds maxFrameSize %zu", sess->payload_len,
                                          sess->inst->maxFrameSize);
                    ABORT_FINALIZE(RS_RET_INVALID_VALUE);
                }
                CHKiRet(sessionAllocatePayloadLogged(sess));
                sess->state = IMBEATS_ST_READ_JSON_PAYLOAD;
                break;
            case IMBEATS_ST_READ_JSON_PAYLOAD:
                iRet = sessionReadPayload(sess);
                if (iRet == RS_RET_RETRY) return iRet;
                CHKiRet(iRet);
                ++reads;
                iRet = lj_append_json_event_owned(&sess->batch, sess->pendingSeq, sess->payload, sess->payload_len,
                                                  sess->payload_alloc_len);
                if (iRet == RS_RET_OK) {
                    sess->payload = NULL;
                    sess->payload_len = 0;
                    sess->payload_alloc_len = 0;
                    sess->payload_filled = 0;
                }
                if (iRet == RS_RET_INVALID_VALUE) {
                    STATSCOUNTER_INC(statsCounter.ctrFramesRejected, statsCounter.mutCtrFramesRejected);
                    sessionSetCloseReason(sess, IMBEATS_LOG_LIMIT,
                                          "the JSON event does not fit into the window: maxBatchBytes %zu reached",
                                          sess->inst->maxBatchBytes);
                } else if (iRet != RS_RET_OK) {
                    sessionSetBufferCloseReason(sess, iRet, "the JSON event", 0);
                }
                CHKiRet(iRet);
                sessionRecordFrameComplete(sess);
                sess->state = (sess->batch.count == sess->batch.window_size) ? IMBEATS_ST_SUBMIT_EVENTS
                                                                             : IMBEATS_ST_READ_FRAME_HDR;
                if (sess->state == IMBEATS_ST_SUBMIT_EVENTS) {
                    sessionRecordWindowComplete(sess);
                    CHKiRet(sessionValidateBatch(sess));
                }
                break;
            case IMBEATS_ST_READ_COMP_LEN:
                iRet = sessionReadStep(sess, sess->fixed, 4);
                if (iRet == RS_RET_RETRY) return iRet;
                CHKiRet(iRet);
                ++reads;
                memcpy(&net32, sess->fixed, sizeof(net32));
                sess->payload_len = ntohl(net32);
                if (sess->payload_len == 0 || sess->payload_len > sess->inst->maxFrameSize) {
                    STATSCOUNTER_INC(statsCounter.ctrFramesRejected, statsCounter.mutCtrFramesRejected);
                    STATSCOUNTER_INC(statsCounter.ctrCompressedRejected, statsCounter.mutCtrCompressedRejected);
                    sessionSetCloseReason(sess, IMBEATS_LOG_LIMIT,
                                          "compressed frame size %zu is zero or exceeds maxFrameSize %zu",
                                          sess->payload_len, sess->inst->maxFrameSize);
                    ABORT_FINALIZE(RS_RET_INVALID_VALUE);
                }
                CHKiRet(sessionAllocatePayloadLogged(sess));
                sess->state = IMBEATS_ST_READ_COMP_PAYLOAD;
                break;
            case IMBEATS_ST_READ_COMP_PAYLOAD:
                iRet = sessionReadPayload(sess);
                if (iRet == RS_RET_RETRY) return iRet;
                CHKiRet(iRet);
                ++reads;
                iRet =
                    lj_parse_compressed_frames(&sess->batch, sess->payload, sess->payload_len, sess->inst->maxFrameSize,
                                               sess->inst->maxDecompressedSize, sess->inst->maxCompressionRatio);
                sessionFreePayload(sess);
                if (iRet == RS_RET_INVALID_VALUE) {
                    STATSCOUNTER_INC(statsCounter.ctrCompressedRejected, statsCounter.mutCtrCompressedRejected);
                    /* the parser reports malformed deflate data, unsupported
                     * nesting and over-expansion with the same return code */
                    sessionSetCloseReason(sess, IMBEATS_LOG_LIMIT,
                                          "compressed frame rejected: malformed data, or expansion beyond "
                                          "maxDecompressedSize %zu / maxCompressionRatio %u",
                                          sess->inst->maxDecompressedSize, (unsigned)sess->inst->maxCompressionRatio);
                } else if (iRet == RS_RET_ZLIB_ERR) {
                    sessionSetCloseReason(sess, IMBEATS_LOG_ERROR, "cannot decompress the frame: zlib setup failed");
                } else if (iRet != RS_RET_OK) {
                    sessionSetBufferCloseReason(sess, iRet, "the decompressed frame", 0);
                }
                CHKiRet(iRet);
                sessionRecordFrameComplete(sess);
                sess->state = (sess->batch.count == sess->batch.window_size) ? IMBEATS_ST_SUBMIT_EVENTS
                                                                             : IMBEATS_ST_READ_FRAME_HDR;
                if (sess->state == IMBEATS_ST_SUBMIT_EVENTS) {
                    sessionRecordWindowComplete(sess);
                    CHKiRet(sessionValidateBatch(sess));
                }
                break;
            case IMBEATS_ST_SUBMIT_EVENTS:
                while (sess->submitIdx < sess->batch.count) {
                    iRet = submitEvent(sess, &sess->batch.events[sess->submitIdx]);
                    if (iRet != RS_RET_OK) {
                        sessionSetCloseReason(sess, IMBEATS_LOG_ERROR, "failed to submit event %zu of the window",
                                              sess->submitIdx + 1);
                    }
                    CHKiRet(iRet);
                    ++sess->submitIdx;
                    if (sess->inst->starvationMaxReads != 0 && ++reads >= sess->inst->starvationMaxReads) {
                        STATSCOUNTER_INC(statsCounter.ctrStarvationProtect, statsCounter.mutCtrStarvationProtect);
                        return RS_RET_OK;
                    }
                }
                sessionPrepareAck(sess);
                break;
            case IMBEATS_ST_SEND_ACK:
                iRet = sessionSendAckStep(sess);
                if (iRet == RS_RET_RETRY) return iRet;
                CHKiRet(iRet);
                ++reads;
                break;
            default:
                sessionSetCloseReason(sess, IMBEATS_LOG_ERROR, "invalid internal session state");
                ABORT_FINALIZE(RS_RET_INVALID_VALUE);
        }
    }
    ABORT_FINALIZE(RS_RET_CLOSED);

finalize_it:
    if (iRet == RS_RET_INVALID_VALUE) {
        STATSCOUNTER_INC(statsCounter.ctrProtocolErrors, statsCounter.mutCtrProtocolErrors);
    }
    RETiRet;
}

static void unlinkSession(instanceConf_t *const inst, session_t *const target) {
    session_t **pp;
    assert(inst != NULL);
    assert(target != NULL);
    for (pp = &inst->sessions; *pp != NULL; pp = &(*pp)->next) {
        if (*pp == target) {
            *pp = target->next;
            target->next = NULL;
            break;
        }
    }
}

static void shutdownSessionSocket(session_t *const sess) {
    if (sess != NULL && sess->sock >= 0) {
        (void)shutdown(sess->sock, SHUT_RDWR);
    }
}

static void shutdownAllSessionSockets(instanceConf_t *const inst) {
    session_t *sess;

    pthread_mutex_lock(&inst->mutSessions);
    for (sess = inst->sessions; sess != NULL; sess = sess->next) {
        shutdownSessionSocket(sess);
    }
    pthread_mutex_unlock(&inst->mutSessions);
}

static void destroyAllSessions(instanceConf_t *const inst) {
    session_t *sess;
    unsigned activeSessions;

    pthread_mutex_lock(&inst->mutSessions);
    sess = inst->sessions;
    inst->sessions = NULL;
    activeSessions = inst->activeSessions;
    inst->activeSessions = 0;
    pthread_mutex_unlock(&inst->mutSessions);

    while (activeSessions > 0) {
        --activeSessions;
        STATSCOUNTER_DEC(statsCounter.ctrConnectionsActive, statsCounter.mutCtrConnectionsActive);
        STATSCOUNTER_INC(statsCounter.ctrConnectionsClosed, statsCounter.mutCtrConnectionsClosed);
    }

    while (sess != NULL) {
        session_t *const next = sess->next;
        sess->next = NULL;
        shutdownSessionSocket(sess);
        destroySession(sess);
        sess = next;
    }
}

static void destroySession(session_t *sess) {
    if (sess == NULL) {
        return;
    }
    sessionFreePayload(sess);
    if (sess->batchActive) {
        lj_batch_free(&sess->batch);
    }
    if (sess->pStrm != NULL) {
        netstrm.Destruct(&sess->pStrm);
    }
    if (sess->fromHostIP != NULL) {
        prop.Destruct(&sess->fromHostIP);
    }
    if (sess->fromHost != NULL) {
        prop.Destruct(&sess->fromHost);
    }
    if (sess->fromHostPort != NULL) {
        prop.Destruct(&sess->fromHostPort);
    }
    free(sess->fromHostFQDN);
    free(sess->fromHostIPStr);
    free(sess->fromHostPortStr);
    free(sess->io);
    free(sess);
}

static void closeSession(session_t *const sess, const rsRetVal closeRet) {
    instanceConf_t *const inst = sess->inst;

    sessionLogClose(sess, closeRet);
#if defined(IMBEATS_HAVE_EPOLL)
    if (inst->epoll_fd >= 0 && sess->sock >= 0) {
        (void)epoll_ctl(inst->epoll_fd, EPOLL_CTL_DEL, sess->sock, NULL);
    }
#endif
    STATSCOUNTER_INC(statsCounter.ctrConnectionsClosed, statsCounter.mutCtrConnectionsClosed);
    pthread_mutex_lock(&inst->mutSessions);
    if (!sess->done) {
        sess->done = 1;
        if (inst->activeSessions > 0) {
            --inst->activeSessions;
            STATSCOUNTER_DEC(statsCounter.ctrConnectionsActive, statsCounter.mutCtrConnectionsActive);
        }
        unlinkSession(inst, sess);
    }
    pthread_mutex_unlock(&inst->mutSessions);
    destroySession(sess);
}

static void enqueueSession(session_t *const sess) {
    instanceConf_t *const inst = sess->inst;

    pthread_mutex_lock(&inst->mutWork);
    if (!sess->done && !sess->inWorkQueue) {
        sess->workNext = NULL;
        if (inst->workTail == NULL) {
            inst->workHead = sess;
        } else {
            inst->workTail->workNext = sess;
        }
        inst->workTail = sess;
        sess->inWorkQueue = 1;
        pthread_cond_signal(&inst->condWork);
    }
    pthread_mutex_unlock(&inst->mutWork);
}

static session_t *dequeueSession(instanceConf_t *const inst) {
    session_t *sess;

    pthread_mutex_lock(&inst->mutWork);
    while (inst->workHead == NULL && !inst->workShutdown && glbl.GetGlobalInputTermState() == 0) {
        pthread_cond_wait(&inst->condWork, &inst->mutWork);
    }
    sess = inst->workHead;
    if (sess != NULL) {
        inst->workHead = sess->workNext;
        if (inst->workHead == NULL) {
            inst->workTail = NULL;
        }
        sess->workNext = NULL;
        sess->inWorkQueue = 0;
    }
    pthread_mutex_unlock(&inst->mutWork);
    return sess;
}

static rsRetVal rearmSession(session_t *const sess) {
#if defined(IMBEATS_HAVE_EPOLL)
    struct epoll_event ev;
    const uint32_t readiness = (sess->ioDirection == NSDSEL_WR) ? EPOLLOUT : EPOLLIN;

    memset(&ev, 0, sizeof(ev));
    ev.events = readiness | EPOLLONESHOT;
    ev.data.ptr = sess->io;
    if (epoll_ctl(sess->inst->epoll_fd, EPOLL_CTL_MOD, sess->sock, &ev) < 0) {
        LogError(errno, RS_RET_ERR_EPOLL_CTL, "imbeats: epoll_ctl MOD failed on session socket %d", sess->sock);
        return RS_RET_ERR_EPOLL_CTL;
    }
    return RS_RET_OK;
#else
    srSleep(0, 100000);
    enqueueSession(sess);
    return RS_RET_OK;
#endif
}

/* peerReady is set only when the caller observed network readiness for the
 * session (epoll path); the subsequent queue wait is then not charged against
 * the session's deadlines. */
static int sessionClaimAwaitingNetwork(session_t *const sess, const int peerReady) {
    const uint64_t now = peerReady ? monotonicMs() : 0;
    int claimed = 0;

    pthread_mutex_lock(&sess->inst->mutSessions);
    if (!sess->done && sess->awaitingNetwork) {
        sess->awaitingNetwork = 0;
        if (peerReady) {
            sessionMarkQueuedReadyLocked(sess, now);
        }
        claimed = 1;
    }
    pthread_mutex_unlock(&sess->inst->mutSessions);
    return claimed;
}

static rsRetVal sessionRearmForNetwork(session_t *const sess) {
    const uint64_t now = monotonicMs();
    int expiredKind;
    rsRetVal iRet = RS_RET_OK;

    /* Publish readiness ownership only after epoll has been rearmed. The
     * listener and timeout scanner use the same mutex to claim that ownership,
     * so neither can close or enqueue this session while epoll_ctl still uses
     * its socket. */
    pthread_mutex_lock(&sess->inst->mutSessions);
    if (sess->done || sess->inst->shuttingDown) {
        iRet = RS_RET_CLOSED;
    } else if ((expiredKind = sessionExpiredLocked(sess, now)) != IMBEATS_TMO_NONE) {
        if (!sess->timedOut) {
            sess->timedOut = expiredKind;
            STATSCOUNTER_INC(statsCounter.ctrSessionsTimedOut, statsCounter.mutCtrSessionsTimedOut);
        }
        iRet = RS_RET_CLOSED;
    } else {
        iRet = rearmSession(sess);
        if (iRet == RS_RET_OK) {
            sess->awaitingNetwork = 1;
        }
    }
    pthread_mutex_unlock(&sess->inst->mutSessions);
    return iRet;
}

static void *workerThread(void *arg) {
    instanceConf_t *const inst = (instanceConf_t *)arg;
    session_t *sess;

    assert(inst != NULL);
    while ((sess = dequeueSession(inst)) != NULL) {
        /* The poll fallback queues sessions without a readiness dispatcher.
         * Clear its published network-wait ownership before processing so the
         * timeout scanner cannot close a worker-owned session. On epoll builds
         * the listener already made the same ownership transfer. */
        (void)sessionClaimAwaitingNetwork(sess, 0);
        sessionForgiveQueueWait(sess);
        const rsRetVal iRet = sessionProcess(sess);
        if (iRet == RS_RET_RETRY) {
            const rsRetVal rearmRet = sessionRearmForNetwork(sess);
            if (rearmRet != RS_RET_OK) {
                closeSession(sess, rearmRet);
            }
        } else if (iRet == RS_RET_OK) {
            /* starvation-protection yield: the session was still making
             * progress, so its wait for the next worker is local delay */
            const uint64_t now = monotonicMs();
            pthread_mutex_lock(&inst->mutSessions);
            sessionMarkQueuedReadyLocked(sess, now);
            pthread_mutex_unlock(&inst->mutSessions);
            enqueueSession(sess);
        } else {
            closeSession(sess, iRet);
        }
    }
    return NULL;
}

static rsRetVal spawnSession(instanceConf_t *const inst, netstrm_t **const ppNewStrm) {
    session_t *sess = NULL;
    struct sockaddr_storage *addr = NULL;
    int reservedSession = 0;
#if defined(IMBEATS_HAVE_EPOLL)
    struct epoll_event ev;
#endif
    DEFiRet;

    assert(ppNewStrm != NULL);
    assert(*ppNewStrm != NULL);

    if (ppNewStrm == NULL || *ppNewStrm == NULL) {
        return RS_RET_INVALID_VALUE;
    }

    pthread_mutex_lock(&inst->mutSessions);
    if (inst->shuttingDown) {
        pthread_mutex_unlock(&inst->mutSessions);
        ABORT_FINALIZE(RS_RET_FORCE_TERM);
    }
    if (inst->activeSessions >= inst->maxSessions) {
        pthread_mutex_unlock(&inst->mutSessions);
        STATSCOUNTER_INC(statsCounter.ctrConnectionsRejected, statsCounter.mutCtrConnectionsRejected);
        {
            char tail[80] = "";
            unsigned suppressed = 0;
            if (instanceLogAllowed(inst, IMBEATS_LOG_MAXSESS, &suppressed)) {
                if (suppressed != 0) {
                    snprintf(tail, sizeof(tail), " (%u similar messages suppressed since the last report)", suppressed);
                }
                LogError(0, RS_RET_MAX_SESS_REACHED, "imbeats: too many sessions - dropping incoming request%s", tail);
            }
        }
        ABORT_FINALIZE(RS_RET_MAX_SESS_REACHED);
    }
    ++inst->activeSessions;
    reservedSession = 1;
    STATSCOUNTER_INC(statsCounter.ctrConnectionsActive, statsCounter.mutCtrConnectionsActive);
    pthread_mutex_unlock(&inst->mutSessions);

    CHKmalloc(sess = calloc(1, sizeof(*sess)));
    sess->sock = -1;
    sess->inst = inst;
    sess->pStrm = *ppNewStrm;
    *ppNewStrm = NULL;
    sess->ioDirection = NSDSEL_RD;
    sess->state = IMBEATS_ST_READ_WINDOW_HDR;
    sess->lastProgressMs = monotonicMs();
    sess->awaitingNetwork = 1;
    CHKiRet(netstrm.GetSock(sess->pStrm, &sess->sock));
    if (inst->bKeepAlive) {
        CHKiRet(netstrm.SetKeepAliveProbes(sess->pStrm, inst->iKeepAliveProbes));
        CHKiRet(netstrm.SetKeepAliveTime(sess->pStrm, inst->iKeepAliveTime));
        CHKiRet(netstrm.SetKeepAliveIntvl(sess->pStrm, inst->iKeepAliveIntvl));
        CHKiRet(netstrm.EnableKeepAlive(sess->pStrm));
    }
    if (inst->gnutlsPriorityString != NULL) {
        CHKiRet(netstrm.SetGnutlsPriorityString(sess->pStrm, inst->gnutlsPriorityString));
    }
    CHKiRet(netstrm.GetRemoteHName(sess->pStrm, &sess->fromHostFQDN));
    if (sess->fromHostFQDN != NULL) {
        CHKiRet(prop.Construct(&sess->fromHost));
        CHKiRet(prop.SetString(sess->fromHost, sess->fromHostFQDN, ustrlen(sess->fromHostFQDN)));
        CHKiRet(prop.ConstructFinalize(sess->fromHost));
    }
    CHKiRet(netstrm.GetRemAddr(sess->pStrm, &addr));
    CHKiRet(createIPProp(addr, &sess->fromHostIP));
    CHKmalloc(sess->fromHostIPStr = strdup(propGetSzStrOrDefault(sess->fromHostIP, "")));
    CHKiRet(createPortProp(addr, &sess->fromHostPort));
    CHKmalloc(sess->fromHostPortStr = strdup(propGetSzStrOrDefault(sess->fromHostPort, "")));
    CHKmalloc(sess->io = calloc(1, sizeof(*sess->io)));
    sess->io->type = IMBEATS_IO_SESSION;
    sess->io->inst = inst;
    sess->io->sess = sess;

    pthread_mutex_lock(&inst->mutSessions);
    if (inst->shuttingDown || sess->done) {
        pthread_mutex_unlock(&inst->mutSessions);
        ABORT_FINALIZE(RS_RET_FORCE_TERM);
    }
    sess->next = inst->sessions;
    inst->sessions = sess;
    pthread_mutex_unlock(&inst->mutSessions);

#if defined(IMBEATS_HAVE_EPOLL)
    memset(&ev, 0, sizeof(ev));
    ev.events = EPOLLIN | EPOLLONESHOT;
    ev.data.ptr = sess->io;
    if (epoll_ctl(inst->epoll_fd, EPOLL_CTL_ADD, sess->sock, &ev) < 0) {
        LogError(errno, RS_RET_ERR_EPOLL_CTL, "imbeats: epoll_ctl ADD failed on session socket %d", sess->sock);
        ABORT_FINALIZE(RS_RET_ERR_EPOLL_CTL);
    }
#else
    enqueueSession(sess);
#endif
    STATSCOUNTER_INC(statsCounter.ctrConnectionsAccepted, statsCounter.mutCtrConnectionsAccepted);
    reservedSession = 0;
    sess = NULL;

finalize_it:
    if (iRet != RS_RET_OK && reservedSession) {
        pthread_mutex_lock(&inst->mutSessions);
        if (inst->activeSessions > 0) {
            --inst->activeSessions;
            STATSCOUNTER_DEC(statsCounter.ctrConnectionsActive, statsCounter.mutCtrConnectionsActive);
        }
        if (sess != NULL) {
            unlinkSession(inst, sess);
        }
        pthread_mutex_unlock(&inst->mutSessions);
    }
    if (iRet != RS_RET_OK && sess != NULL) {
        destroySession(sess);
    }
    RETiRet;
}

static rsRetVal startWorkerPool(instanceConf_t *const inst) {
    unsigned i;
    DEFiRet;

    assert(inst != NULL);
    CHKmalloc(inst->worker_tids = calloc(inst->workerThreads, sizeof(pthread_t)));
    for (i = 0; i < inst->workerThreads; ++i) {
        if (pthread_create(&inst->worker_tids[i], NULL, workerThread, inst) != 0) {
            ABORT_FINALIZE(RS_RET_IO_ERROR);
        }
        ++inst->workersStarted;
    }

finalize_it:
    RETiRet;
}

static void stopWorkerPool(instanceConf_t *const inst) {
    unsigned i;

    pthread_mutex_lock(&inst->mutWork);
    inst->workShutdown = 1;
    pthread_cond_broadcast(&inst->condWork);
    pthread_mutex_unlock(&inst->mutWork);
    for (i = 0; i < inst->workersStarted; ++i) {
        pthread_join(inst->worker_tids[i], NULL);
    }
    free(inst->worker_tids);
    inst->worker_tids = NULL;
    inst->workersStarted = 0;
}

static rsRetVal acceptReadyListener(instanceConf_t *const inst, const size_t idx) {
    unsigned accepted = 0;
    DEFiRet;

    while (accepted < IMBEATS_ACCEPT_BATCH_LIMIT && !instanceIsShuttingDown(inst) &&
           glbl.GetGlobalInputTermState() == 0) {
        netstrm_t *pNewStrm = NULL;
        char connInfo[TCPSRV_CONNINFO_SIZE];

        memset(connInfo, 0, sizeof(connInfo));
        iRet = netstrm.AcceptConnReq(inst->listeners[idx], &pNewStrm, connInfo);
        if (iRet == RS_RET_NO_MORE_DATA) {
            iRet = RS_RET_OK;
            break;
        }
        if (iRet == RS_RET_OK) {
            ++accepted;
            iRet = spawnSession(inst, &pNewStrm);
            if (iRet != RS_RET_OK && pNewStrm != NULL) {
                netstrm.Destruct(&pNewStrm);
            }
            if (iRet == RS_RET_MAX_SESS_REACHED) {
                iRet = RS_RET_OK;
            }
            CHKiRet(iRet);
        } else {
            break;
        }
    }

finalize_it:
    RETiRet;
}

#if defined(IMBEATS_HAVE_EPOLL)
static rsRetVal addEpollListener(instanceConf_t *const inst, const size_t idx) {
    struct epoll_event ev;
    DEFiRet;

    memset(&ev, 0, sizeof(ev));
    ev.events = EPOLLIN | EPOLLONESHOT;
    ev.data.ptr = &inst->listener_descs[idx];
    if (epoll_ctl(inst->epoll_fd, EPOLL_CTL_ADD, inst->listener_socks[idx], &ev) < 0) {
        LogError(errno, RS_RET_ERR_EPOLL_CTL, "imbeats: epoll_ctl ADD failed on listener socket %d",
                 inst->listener_socks[idx]);
        ABORT_FINALIZE(RS_RET_ERR_EPOLL_CTL);
    }

finalize_it:
    RETiRet;
}

static rsRetVal rearmListener(instanceConf_t *const inst, const size_t idx) {
    struct epoll_event ev;
    DEFiRet;

    memset(&ev, 0, sizeof(ev));
    ev.events = EPOLLIN | EPOLLONESHOT;
    ev.data.ptr = &inst->listener_descs[idx];
    if (epoll_ctl(inst->epoll_fd, EPOLL_CTL_MOD, inst->listener_socks[idx], &ev) < 0) {
        LogError(errno, RS_RET_ERR_EPOLL_CTL, "imbeats: epoll_ctl MOD failed on listener socket %d",
                 inst->listener_socks[idx]);
        ABORT_FINALIZE(RS_RET_ERR_EPOLL_CTL);
    }

finalize_it:
    RETiRet;
}

/* Rearm listeners that were left disarmed after an accept(2) error once their
 * retry delay has passed. Without this, a transient resource shortage would
 * stop the listener from accepting connections until restart.
 */
static void rearmDeferredListeners(instanceConf_t *const inst) {
    const uint64_t now = monotonicMs();
    size_t i;

    for (i = 0; i < inst->listener_count && !instanceIsShuttingDown(inst); ++i) {
        imbeats_io_t *const io = &inst->listener_descs[i];
        if (io->rearm_pending && now >= io->rearm_due_ms) {
            if (rearmListener(inst, i) == RS_RET_OK) {
                io->rearm_pending = 0;
            } else {
                /* keep the listener scheduled; a failed rearm must not
                 * leave it disarmed until restart */
                io->rearm_due_ms = now + IMBEATS_ACCEPT_ERR_REARM_DELAY_MS;
            }
        }
    }
}
#endif

static void report_listener_startup(instanceConf_t *const inst, const rsRetVal result) {
    if (!runConf->globals.bRequireAllInputs) return;
    pthread_mutex_lock(&inst->mut_startup);
    inst->startup_result = result;
    inst->startup_reported = 1;
    pthread_cond_broadcast(&inst->cond_startup);
    while (result == RS_RET_OK && !inst->startup_proceed) pthread_cond_wait(&inst->cond_startup, &inst->mut_startup);
    pthread_mutex_unlock(&inst->mut_startup);
}

static void *listenerThread(void *arg) {
    instanceConf_t *const inst = (instanceConf_t *)arg;
    size_t i;

    assert(inst != NULL);
    if (startWorkerPool(inst) != RS_RET_OK) {
        report_listener_startup(inst, RS_RET_IO_ERROR);
        setInstanceShuttingDown(inst);
        stopWorkerPool(inst);
        return NULL;
    }

#if defined(IMBEATS_HAVE_EPOLL)
    inst->epoll_fd = epoll_create(100);
    if (inst->epoll_fd < 0) {
        LogError(errno, RS_RET_EPOLL_CR_FAILED, "imbeats: epoll_create failed");
        report_listener_startup(inst, RS_RET_EPOLL_CR_FAILED);
        setInstanceShuttingDown(inst);
        stopWorkerPool(inst);
        return NULL;
    }
    for (i = 0; i < inst->listener_count; ++i) {
        if (addEpollListener(inst, i) != RS_RET_OK) {
            setInstanceShuttingDown(inst);
            break;
        }
    }
    report_listener_startup(inst, instanceIsShuttingDown(inst) ? RS_RET_ERR_EPOLL_CTL : RS_RET_OK);

    while (glbl.GetGlobalInputTermState() == 0 && !instanceIsShuttingDown(inst)) {
        struct epoll_event events[64];
        const int nfds = epoll_wait(inst->epoll_fd, events, sizeof(events) / sizeof(events[0]), 1000);
        int n;

        if (nfds < 0 && errno == EINTR) {
            continue;
        }
        if (nfds < 0) {
            LogError(errno, RS_RET_ERR_EPOLL, "imbeats: epoll_wait failed");
            continue;
        }
        for (n = 0; n < nfds && !instanceIsShuttingDown(inst); ++n) {
            imbeats_io_t *const io = (imbeats_io_t *)events[n].data.ptr;
            if (io == NULL) {
                continue;
            }
            if (io->type == IMBEATS_IO_LISTENER) {
                const rsRetVal acceptRet = acceptReadyListener(inst, io->listener_idx);
                /* An accept(2) error can leave the pending connection readable
                 * (for example EMFILE/ENFILE). Keep the listener disarmed for a
                 * short delay to avoid an epoll busy loop, then rearm it from
                 * rearmDeferredListeners(). RS_RET_ACCEPT_ERR does not tell
                 * which errno occurred, so errors that already consumed their
                 * connection (e.g. ECONNABORTED, EPROTO) take the same delay;
                 * this only postpones new connections by up to that delay.
                 * Other accept results rearm immediately.
                 */
                if (acceptRet == RS_RET_ACCEPT_ERR) {
                    io->rearm_pending = 1;
                    io->rearm_due_ms = monotonicMs() + IMBEATS_ACCEPT_ERR_REARM_DELAY_MS;
                } else if (!instanceIsShuttingDown(inst)) {
                    (void)rearmListener(inst, io->listener_idx);
                }
            } else if (io->type == IMBEATS_IO_SESSION && io->sess != NULL) {
                if (sessionClaimAwaitingNetwork(io->sess, 1)) {
                    if ((events[n].events & (EPOLLERR | EPOLLHUP)) != 0) {
                        closeSession(io->sess, RS_RET_CLOSED);
                    } else {
                        enqueueSession(io->sess);
                    }
                }
            }
        }
        rearmDeferredListeners(inst);
        shutdownExpiredSessions(inst);
    }
    /* Workers may still process session events queued before shutdown and call
     * epoll_ctl() from rearmSession()/closeSession(). Join them before closing
     * the shared epoll fd so shutdown does not race with those operations.
     */
    stopWorkerPool(inst);
    close(inst->epoll_fd);
    inst->epoll_fd = -1;
#else
    struct pollfd *pfds = calloc(inst->listener_count, sizeof(struct pollfd));
    if (pfds == NULL) {
        report_listener_startup(inst, RS_RET_OUT_OF_MEMORY);
        setInstanceShuttingDown(inst);
        stopWorkerPool(inst);
        return NULL;
    }
    report_listener_startup(inst, RS_RET_OK);
    while (glbl.GetGlobalInputTermState() == 0 && !instanceIsShuttingDown(inst)) {
        memset(pfds, 0, inst->listener_count * sizeof(struct pollfd));
        for (i = 0; i < inst->listener_count; ++i) {
            pfds[i].fd = inst->listener_socks[i];
            pfds[i].events = POLLIN;
        }
        if (poll(pfds, inst->listener_count, 1000) > 0) {
            for (i = 0; i < inst->listener_count; ++i) {
                if ((pfds[i].revents & POLLIN) != 0) {
                    (void)acceptReadyListener(inst, i);
                }
            }
        }
        shutdownExpiredSessions(inst);
    }
    free(pfds);
#endif
#if !defined(IMBEATS_HAVE_EPOLL)
    stopWorkerPool(inst);
#endif
    return NULL;
}

static rsRetVal destroyInstanceRuntime(instanceConf_t *inst) {
    size_t i;

    setInstanceShuttingDown(inst);
    pthread_mutex_lock(&inst->mut_startup);
    inst->startup_proceed = 1;
    pthread_cond_broadcast(&inst->cond_startup);
    pthread_mutex_unlock(&inst->mut_startup);
    shutdownAllSessionSockets(inst);
    if (inst->listener_running) {
        pthread_join(inst->listener_tid, NULL);
        inst->listener_running = 0;
    }
    destroyAllSessions(inst);

    for (i = 0; i < inst->listener_count; ++i) {
        if (inst->listeners[i] != NULL) {
            netstrm.Destruct(&inst->listeners[i]);
        }
    }
    free(inst->listeners);
    inst->listeners = NULL;
    free(inst->listener_socks);
    inst->listener_socks = NULL;
    free(inst->listener_descs);
    inst->listener_descs = NULL;
    inst->listener_count = 0;
    inst->listener_cap = 0;
    if (inst->pNS != NULL) {
        netstrms.Destruct(&inst->pNS);
    }
    return RS_RET_OK;
}

static rsRetVal createInstance(instanceConf_t **const pinst) {
    instanceConf_t *inst;
    DEFiRet;

    CHKmalloc(inst = calloc(1, sizeof(*inst)));
    pthread_mutex_init(&inst->mutSessions, NULL);
    pthread_mutex_init(&inst->mutWork, NULL);
    pthread_cond_init(&inst->condWork, NULL);
    pthread_mutex_init(&inst->mut_startup, NULL);
    pthread_cond_init(&inst->cond_startup, NULL);
    inst->iStrmDrvrMode = 0;
    inst->maxWindowSize = IMBEATS_DEFAULT_MAX_WINDOW_SIZE;
    inst->maxFrameSize = IMBEATS_DEFAULT_MAX_FRAME_SIZE;
    inst->max_message_size = 0;
    oversizeOptsInit(&inst->oversize);
    inst->maxDecompressedSize = IMBEATS_DEFAULT_MAX_DECOMPRESSED_SIZE;
    inst->maxBatchBytes = IMBEATS_DEFAULT_MAX_BATCH_BYTES;
    inst->maxInFlightBytes = IMBEATS_DEFAULT_MAX_IN_FLIGHT_BYTES;
    inst->maxCompressionRatio = IMBEATS_DEFAULT_MAX_COMPRESSION_RATIO;
    inst->idleTimeout = IMBEATS_DEFAULT_IDLE_TIMEOUT;
    inst->frameTimeout = IMBEATS_DEFAULT_FRAME_TIMEOUT;
    inst->windowTimeout = IMBEATS_DEFAULT_WINDOW_TIMEOUT;
    inst->maxSessions = IMBEATS_DEFAULT_MAX_SESSIONS;
    inst->workerThreads = IMBEATS_DEFAULT_WORKER_THREADS;
    inst->starvationMaxReads = IMBEATS_DEFAULT_STARVATION_MAX_READS;
#if defined(IMBEATS_HAVE_EPOLL)
    inst->epoll_fd = -1;
#endif
    if (loadModConf->tail == NULL) {
        loadModConf->root = loadModConf->tail = inst;
    } else {
        loadModConf->tail->next = inst;
        loadModConf->tail = inst;
    }
    *pinst = inst;

finalize_it:
    RETiRet;
}

BEGINnewInpInst
    struct cnfparamvals *pvals;
    instanceConf_t *inst = NULL;
    int i;
    CODESTARTnewInpInst;
    pvals = nvlstGetParams(lst, &inppblk, NULL);
    if (pvals == NULL) {
        ABORT_FINALIZE(RS_RET_MISSING_CNFPARAMS);
    }
    CHKiRet(createInstance(&inst));
    for (i = 0; i < inppblk.nParams; ++i) {
        int j;
        if (!pvals[i].bUsed) continue;
        if (!strcmp(inppblk.descr[i].name, "port")) {
            CHKiRet(setCnfString(&inst->port, pvals[i].val.d.estr));
        } else if (!strcmp(inppblk.descr[i].name, "address")) {
            CHKiRet(setCnfString(&inst->address, pvals[i].val.d.estr));
        } else if (!strcmp(inppblk.descr[i].name, "ruleset")) {
            CHKiRet(setCnfString(&inst->pszBindRuleset, pvals[i].val.d.estr));
        } else if (!strcmp(inppblk.descr[i].name, "name")) {
            CHKiRet(setCnfString(&inst->pszInputName, pvals[i].val.d.estr));
        } else if (!strcmp(inppblk.descr[i].name, "listenportfilename")) {
            CHKiRet(setCnfString(&inst->pszLstnPortFileName, pvals[i].val.d.estr));
        } else if (!strcmp(inppblk.descr[i].name, "networknamespace")) {
            CHKiRet(setCnfCString(&inst->pszNetworkNamespace, pvals[i].val.d.estr));
        } else if (!strcmp(inppblk.descr[i].name, "streamdriver.name")) {
            CHKiRet(setCnfString(&inst->pszStrmDrvrName, pvals[i].val.d.estr));
        } else if (!strcmp(inppblk.descr[i].name, "streamdriver.mode")) {
            inst->iStrmDrvrMode = (int)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "streamdriver.authmode")) {
            CHKiRet(setCnfString(&inst->pszStrmDrvrAuthMode, pvals[i].val.d.estr));
        } else if (!strcmp(inppblk.descr[i].name, "streamdriver.permitexpiredcerts")) {
            CHKiRet(setCnfString(&inst->pszStrmDrvrPermitExpiredCerts, pvals[i].val.d.estr));
        } else if (!strcmp(inppblk.descr[i].name, "streamdriver.cafile")) {
            CHKiRet(setCnfString(&inst->pszStrmDrvrCAFile, pvals[i].val.d.estr));
        } else if (!strcmp(inppblk.descr[i].name, "streamdriver.crlfile")) {
            CHKiRet(setCnfString(&inst->pszStrmDrvrCRLFile, pvals[i].val.d.estr));
        } else if (!strcmp(inppblk.descr[i].name, "streamdriver.keyfile")) {
            CHKiRet(setCnfString(&inst->pszStrmDrvrKeyFile, pvals[i].val.d.estr));
        } else if (!strcmp(inppblk.descr[i].name, "streamdriver.certfile")) {
            CHKiRet(setCnfString(&inst->pszStrmDrvrCertFile, pvals[i].val.d.estr));
        } else if (!strcmp(inppblk.descr[i].name, "streamdriver.checkextendedkeypurpose")) {
            inst->iStrmDrvrExtendedCertCheck = (int)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "streamdriver.prioritizesan")) {
            inst->iStrmDrvrSANPreference = (int)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "streamdriver.tlsverifydepth")) {
            inst->iStrmTlsVerifyDepth = (int)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "streamdriver.tlsrevocationcheck")) {
            inst->iStrmTlsRevocationCheck = (int)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "permittedpeer")) {
            for (j = 0; j < pvals[i].val.d.ar->nmemb; ++j) {
                uchar *peer = NULL;
                CHKiRet(setCnfString(&peer, pvals[i].val.d.ar->arr[j]));
                iRet = net.AddPermittedPeer(&inst->pPermPeersRoot, peer);
                free(peer);
                inst->permittedPeersResult = iRet;
                CHKiRet(iRet);
            }
        } else if (!strcmp(inppblk.descr[i].name, "keepalive")) {
            inst->bKeepAlive = (int)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "keepalive.probes")) {
            inst->iKeepAliveProbes = (int)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "keepalive.time")) {
            inst->iKeepAliveTime = (int)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "keepalive.interval")) {
            inst->iKeepAliveIntvl = (int)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "gnutlsprioritystring")) {
            CHKiRet(setCnfString(&inst->gnutlsPriorityString, pvals[i].val.d.estr));
        } else if (!strcmp(inppblk.descr[i].name, "maxwindowsize")) {
            CHKiRet(validateUInt32Limit("maxWindowSize", pvals[i].val.d.n, IMBEATS_MAX_WINDOW_SIZE_LIMIT,
                                        &inst->maxWindowSize));
        } else if (!strcmp(inppblk.descr[i].name, "maxframesize")) {
            CHKiRet(
                validateSizeLimit("maxFrameSize", pvals[i].val.d.n, IMBEATS_MAX_BYTE_SIZE_LIMIT, &inst->maxFrameSize));
        } else if (!strcmp(inppblk.descr[i].name, "maxmessagesize")) {
            CHKiRet(validateSizeLimit("maxMessageSize", pvals[i].val.d.n, INT_MAX, &inst->max_message_size));
        } else if (!strcmp(inppblk.descr[i].name, "oversizemsg.errorfile")) {
            free(inst->oversize.error_file);
            CHKmalloc(inst->oversize.error_file = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(inppblk.descr[i].name, "oversizemsg.errorfile.rotation.sizelimit")) {
            inst->oversize.size_limit = (int64)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "oversizemsg.report")) {
            inst->oversize.report = (int)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "oversizemsg.input.mode")) {
            char *const modeStr = es_str2cstr(pvals[i].val.d.estr, NULL);
            CHKmalloc(modeStr);
            iRet = oversizeOptsSetMode(&inst->oversize, "imbeats", (uchar *)modeStr, 0);
            free(modeStr);
            CHKiRet(iRet);
        } else if (!strcmp(inppblk.descr[i].name, "maxdecompressedsize")) {
            CHKiRet(validateSizeLimit("maxDecompressedSize", pvals[i].val.d.n, IMBEATS_MAX_BYTE_SIZE_LIMIT,
                                      &inst->maxDecompressedSize));
        } else if (!strcmp(inppblk.descr[i].name, "maxbatchbytes")) {
            CHKiRet(validateSizeLimit("maxBatchBytes", pvals[i].val.d.n, IMBEATS_MAX_BYTE_SIZE_LIMIT,
                                      &inst->maxBatchBytes));
        } else if (!strcmp(inppblk.descr[i].name, "maxinflightbytes")) {
            CHKiRet(validateSizeLimit("maxInFlightBytes", pvals[i].val.d.n, IMBEATS_MAX_IN_FLIGHT_BYTES_LIMIT,
                                      &inst->maxInFlightBytes));
        } else if (!strcmp(inppblk.descr[i].name, "maxcompressionratio")) {
            CHKiRet(validateUInt32Limit("maxCompressionRatio", pvals[i].val.d.n, IMBEATS_MAX_COMPRESSION_RATIO_LIMIT,
                                        &inst->maxCompressionRatio));
        } else if (!strcmp(inppblk.descr[i].name, "idletimeout")) {
            CHKiRet(validateTimeout("idleTimeout", pvals[i].val.d.n, &inst->idleTimeout));
        } else if (!strcmp(inppblk.descr[i].name, "frametimeout")) {
            CHKiRet(validateTimeout("frameTimeout", pvals[i].val.d.n, &inst->frameTimeout));
        } else if (!strcmp(inppblk.descr[i].name, "windowtimeout")) {
            CHKiRet(validateTimeout("windowTimeout", pvals[i].val.d.n, &inst->windowTimeout));
        } else if (!strcmp(inppblk.descr[i].name, "maxsessions")) {
            inst->maxSessions = normalizeMaxSessions(pvals[i].val.d.n);
        } else if (!strcmp(inppblk.descr[i].name, "workerthreads")) {
            if (pvals[i].val.d.n > IMBEATS_MAX_WORKER_THREADS) {
                LogError(0, RS_RET_PARAM_ERROR,
                         "imbeats: invalid value for 'workerThreads' parameter given is %lld, valid range is 1..%u",
                         (long long)pvals[i].val.d.n, IMBEATS_MAX_WORKER_THREADS);
                ABORT_FINALIZE(RS_RET_PARAM_ERROR);
            }
            inst->workerThreads = (unsigned)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "starvationprotection.maxreads")) {
            inst->starvationMaxReads = (unsigned)pvals[i].val.d.n;
        }
    }
    if (inst->pszInputName != NULL) {
        CHKiRet(prop.Construct(&inst->pInputName));
        CHKiRet(prop.SetString(inst->pInputName, inst->pszInputName, ustrlen(inst->pszInputName)));
        CHKiRet(prop.ConstructFinalize(inst->pInputName));
    }
    /* Set last: createInstance() already linked the instance into the module
     * config, so a parameter error above must leave it inactive. */
    inst->validated = 1;

finalize_it:
    CODE_STD_FINALIZERnewInpInst if (pvals != NULL) cnfparamvalsDestruct(pvals, &inppblk);
ENDnewInpInst

BEGINbeginCnfLoad
    CODESTARTbeginCnfLoad;
    loadModConf = pModConf;
    pModConf->pConf = pConf;
ENDbeginCnfLoad

BEGINsetModCnf
    struct cnfparamvals *pvals = NULL;
    CODESTARTsetModCnf;
    pvals = nvlstGetParams(lst, &modpblk, NULL);
    if (pvals != NULL) cnfparamvalsDestruct(pvals, &modpblk);
ENDsetModCnf

BEGINendCnfLoad
    CODESTARTendCnfLoad;
    loadModConf = NULL;
ENDendCnfLoad

BEGINcheckCnf
    instanceConf_t *inst;
    CODESTARTcheckCnf;
    for (inst = pModConf->root; inst != NULL; inst = inst->next) {
        std_checkRuleset(pModConf, inst);
    }
ENDcheckCnf

BEGINactivateCnfPrePrivDrop
    CODESTARTactivateCnfPrePrivDrop;
    runModConf = pModConf;
ENDactivateCnfPrePrivDrop

BEGINactivateCnf
    instanceConf_t *inst;
    CODESTARTactivateCnf;
    for (inst = pModConf->root; inst != NULL; inst = inst->next) {
        if (inst->max_message_size > (size_t)glblGetMaxLine(pModConf->pConf)) {
            LogMsg(0, RS_RET_OK, LOG_WARNING,
                   "imbeats: input maxMessageSize %zu exceeds global maxMessageSize %d - the global limit is used",
                   inst->max_message_size, glblGetMaxLine(pModConf->pConf));
        }
        if (inst->pszBindRuleset != NULL) {
            const rsRetVal localRet = ruleset.GetRuleset(pModConf->pConf, &inst->pBindRuleset, inst->pszBindRuleset);
            if (localRet != RS_RET_OK) {
                iRet = localRet;
                break;
            }
        }
    }
ENDactivateCnf

BEGINfreeCnf
    instanceConf_t *inst, *del;
    CODESTARTfreeCnf;
    for (inst = pModConf->root; inst != NULL;) {
        del = inst;
        inst = inst->next;
        destroyInstanceRuntime(del);
        free(del->port);
        free(del->address);
        oversizeOptsDestruct(&del->oversize);
        free(del->pszBindRuleset);
        free(del->pszInputName);
        free(del->pszLstnPortFileName);
        free(del->pszNetworkNamespace);
        free(del->pszStrmDrvrName);
        free(del->pszStrmDrvrAuthMode);
        free(del->pszStrmDrvrPermitExpiredCerts);
        free(del->pszStrmDrvrCAFile);
        free(del->pszStrmDrvrCRLFile);
        free(del->pszStrmDrvrKeyFile);
        free(del->pszStrmDrvrCertFile);
        free(del->gnutlsPriorityString);
        if (del->pPermPeersRoot != NULL) {
            net.DestructPermittedPeers(&del->pPermPeersRoot);
        }
        if (del->pInputName != NULL) {
            prop.Destruct(&del->pInputName);
        }
        pthread_mutex_destroy(&del->mutSessions);
        pthread_mutex_destroy(&del->mutWork);
        pthread_cond_destroy(&del->condWork);
        pthread_mutex_destroy(&del->mut_startup);
        pthread_cond_destroy(&del->cond_startup);
        free(del);
    }
ENDfreeCnf

BEGINrunInput
    instanceConf_t *inst;
    CODESTARTrunInput;
    for (inst = runModConf->root; inst != NULL; inst = inst->next) {
        if (!inst->validated || inst->permittedPeersResult != RS_RET_OK) continue;
        clearInstanceShuttingDown(inst);
        pthread_mutex_lock(&inst->mutWork);
        inst->workShutdown = 0;
        pthread_mutex_unlock(&inst->mutWork);
        if (!runConf->globals.bRequireAllInputs) CHKiRet(buildListeners(inst));
        if (!runConf->globals.bRequireAllInputs) {
            if (pthread_create(&inst->listener_tid, NULL, listenerThread, inst) != 0) {
                ABORT_FINALIZE(RS_RET_IO_ERROR);
            }
            inst->listener_running = 1;
        } else {
            pthread_mutex_lock(&inst->mut_startup);
            inst->startup_proceed = 1;
            pthread_cond_broadcast(&inst->cond_startup);
            pthread_mutex_unlock(&inst->mut_startup);
        }
    }
    while (glbl.GetGlobalInputTermState() == 0) {
        srSleep(0, 250000);
    }
    for (inst = runModConf->root; inst != NULL; inst = inst->next) {
        destroyInstanceRuntime(inst);
    }
finalize_it:
ENDrunInput

BEGINwillRun
    instanceConf_t *inst;
    CODESTARTwillRun;
    if (runConf->globals.bRequireAllInputs) {
        for (inst = runModConf->root; inst != NULL; inst = inst->next) {
            if (!inst->validated) ABORT_FINALIZE(RS_RET_INVALID_PARAMS);
            CHKiRet(inst->permittedPeersResult);
            CHKiRet(buildListeners(inst));
            if (inst->listener_count == 0) ABORT_FINALIZE(RS_RET_NO_LISTNERS);
            if (pthread_create(&inst->listener_tid, NULL, listenerThread, inst) != 0) {
                ABORT_FINALIZE(RS_RET_IO_ERROR);
            }
            inst->listener_running = 1;
            pthread_mutex_lock(&inst->mut_startup);
            while (!inst->startup_reported) pthread_cond_wait(&inst->cond_startup, &inst->mut_startup);
            iRet = inst->startup_result;
            pthread_mutex_unlock(&inst->mut_startup);
            if (iRet != RS_RET_OK) FINALIZE;
        }
    }
finalize_it:
ENDwillRun

BEGINafterRun
    CODESTARTafterRun;
ENDafterRun

BEGINmodExit
    CODESTARTmodExit;
    if (pInputName != NULL) {
        prop.Destruct(&pInputName);
    }
    if (statsCounter.stats != NULL) {
        statsobj.Destruct(&statsCounter.stats);
    }
    objRelease(statsobj, CORE_COMPONENT);
    objRelease(glbl, CORE_COMPONENT);
    objRelease(net, LM_NET_FILENAME);
    objRelease(netstrm, LM_NETSTRMS_FILENAME);
    objRelease(netstrms, LM_NETSTRMS_FILENAME);
    objRelease(prop, CORE_COMPONENT);
    objRelease(ruleset, CORE_COMPONENT);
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
    *ipIFVersProvided = CURR_MOD_IF_VERSION;
    CODEmodInit_QueryRegCFSLineHdlr;
    CHKiRet(objUse(glbl, CORE_COMPONENT));
    CHKiRet(objUse(net, LM_NET_FILENAME));
    CHKiRet(objUse(netstrm, LM_NETSTRMS_FILENAME));
    CHKiRet(objUse(netstrms, LM_NETSTRMS_FILENAME));
    CHKiRet(objUse(prop, CORE_COMPONENT));
    CHKiRet(objUse(ruleset, CORE_COMPONENT));
    CHKiRet(objUse(statsobj, CORE_COMPONENT));

    CHKiRet(prop.Construct(&pInputName));
    CHKiRet(prop.SetString(pInputName, UCHAR_CONSTANT("imbeats"), sizeof("imbeats") - 1));
    CHKiRet(prop.ConstructFinalize(pInputName));

    CHKiRet(statsobj.Construct(&statsCounter.stats));
    CHKiRet(statsobj.SetName(statsCounter.stats, UCHAR_CONSTANT("imbeats")));
    CHKiRet(statsobj.SetOrigin(statsCounter.stats, UCHAR_CONSTANT("imbeats")));
    STATSCOUNTER_INIT(statsCounter.ctrConnectionsAccepted, statsCounter.mutCtrConnectionsAccepted);
    STATSCOUNTER_INIT(statsCounter.ctrConnectionsClosed, statsCounter.mutCtrConnectionsClosed);
    STATSCOUNTER_INIT(statsCounter.ctrProtocolErrors, statsCounter.mutCtrProtocolErrors);
    STATSCOUNTER_INIT(statsCounter.ctrBatchesReceived, statsCounter.mutCtrBatchesReceived);
    STATSCOUNTER_INIT(statsCounter.ctrBatchesAcked, statsCounter.mutCtrBatchesAcked);
    STATSCOUNTER_INIT(statsCounter.ctrEventsReceived, statsCounter.mutCtrEventsReceived);
    STATSCOUNTER_INIT(statsCounter.ctrEventsSubmitted, statsCounter.mutCtrEventsSubmitted);
    STATSCOUNTER_INIT(statsCounter.ctrEventsFailed, statsCounter.mutCtrEventsFailed);
    STATSCOUNTER_INIT(statsCounter.ctrCompressedFrames, statsCounter.mutCtrCompressedFrames);
    STATSCOUNTER_INIT(statsCounter.ctrJsonDecodeFailures, statsCounter.mutCtrJsonDecodeFailures);
    STATSCOUNTER_INIT(statsCounter.ctrAckFailures, statsCounter.mutCtrAckFailures);
    STATSCOUNTER_INIT(statsCounter.ctrWindowsRejected, statsCounter.mutCtrWindowsRejected);
    STATSCOUNTER_INIT(statsCounter.ctrFramesRejected, statsCounter.mutCtrFramesRejected);
    STATSCOUNTER_INIT(statsCounter.ctrCompressedRejected, statsCounter.mutCtrCompressedRejected);
    STATSCOUNTER_INIT(statsCounter.ctrConnectionsActive, statsCounter.mutCtrConnectionsActive);
    STATSCOUNTER_INIT(statsCounter.ctrConnectionsRejected, statsCounter.mutCtrConnectionsRejected);
    STATSCOUNTER_INIT(statsCounter.ctrStarvationProtect, statsCounter.mutCtrStarvationProtect);
    STATSCOUNTER_INIT(statsCounter.ctrResourceBytes, statsCounter.mutCtrResourceBytes);
    STATSCOUNTER_INIT(statsCounter.ctrResourceRejected, statsCounter.mutCtrResourceRejected);
    STATSCOUNTER_INIT(statsCounter.ctrSessionsTimedOut, statsCounter.mutCtrSessionsTimedOut);
    CHKiRet(statsobj.AddCounter(statsCounter.stats, UCHAR_CONSTANT("connections.accepted"), ctrType_IntCtr,
                                CTR_FLAG_RESETTABLE, &statsCounter.ctrConnectionsAccepted));
    CHKiRet(statsobj.AddCounter(statsCounter.stats, UCHAR_CONSTANT("connections.closed"), ctrType_IntCtr,
                                CTR_FLAG_RESETTABLE, &statsCounter.ctrConnectionsClosed));
    CHKiRet(statsobj.AddCounter(statsCounter.stats, UCHAR_CONSTANT("protocol_errors"), ctrType_IntCtr,
                                CTR_FLAG_RESETTABLE, &statsCounter.ctrProtocolErrors));
    CHKiRet(statsobj.AddCounter(statsCounter.stats, UCHAR_CONSTANT("batches.received"), ctrType_IntCtr,
                                CTR_FLAG_RESETTABLE, &statsCounter.ctrBatchesReceived));
    CHKiRet(statsobj.AddCounter(statsCounter.stats, UCHAR_CONSTANT("batches.acked"), ctrType_IntCtr,
                                CTR_FLAG_RESETTABLE, &statsCounter.ctrBatchesAcked));
    CHKiRet(statsobj.AddCounter(statsCounter.stats, UCHAR_CONSTANT("events.received"), ctrType_IntCtr,
                                CTR_FLAG_RESETTABLE, &statsCounter.ctrEventsReceived));
    CHKiRet(statsobj.AddCounter(statsCounter.stats, UCHAR_CONSTANT("events.submitted"), ctrType_IntCtr,
                                CTR_FLAG_RESETTABLE, &statsCounter.ctrEventsSubmitted));
    CHKiRet(statsobj.AddCounter(statsCounter.stats, UCHAR_CONSTANT("events.failed"), ctrType_IntCtr,
                                CTR_FLAG_RESETTABLE, &statsCounter.ctrEventsFailed));
    CHKiRet(statsobj.AddCounter(statsCounter.stats, UCHAR_CONSTANT("compressed_frames"), ctrType_IntCtr,
                                CTR_FLAG_RESETTABLE, &statsCounter.ctrCompressedFrames));
    CHKiRet(statsobj.AddCounter(statsCounter.stats, UCHAR_CONSTANT("json_decode_failures"), ctrType_IntCtr,
                                CTR_FLAG_RESETTABLE, &statsCounter.ctrJsonDecodeFailures));
    CHKiRet(statsobj.AddCounter(statsCounter.stats, UCHAR_CONSTANT("ack_failures"), ctrType_IntCtr, CTR_FLAG_RESETTABLE,
                                &statsCounter.ctrAckFailures));
    CHKiRet(statsobj.AddCounter(statsCounter.stats, UCHAR_CONSTANT("windows.rejected"), ctrType_IntCtr,
                                CTR_FLAG_RESETTABLE, &statsCounter.ctrWindowsRejected));
    CHKiRet(statsobj.AddCounter(statsCounter.stats, UCHAR_CONSTANT("frames.rejected"), ctrType_IntCtr,
                                CTR_FLAG_RESETTABLE, &statsCounter.ctrFramesRejected));
    CHKiRet(statsobj.AddCounter(statsCounter.stats, UCHAR_CONSTANT("compressed.rejected"), ctrType_IntCtr,
                                CTR_FLAG_RESETTABLE, &statsCounter.ctrCompressedRejected));
    CHKiRet(statsobj.AddCounter(statsCounter.stats, UCHAR_CONSTANT("connections.active"), ctrType_IntCtr, CTR_FLAG_NONE,
                                &statsCounter.ctrConnectionsActive));
    CHKiRet(statsobj.AddCounter(statsCounter.stats, UCHAR_CONSTANT("connections.rejected"), ctrType_IntCtr,
                                CTR_FLAG_RESETTABLE, &statsCounter.ctrConnectionsRejected));
    CHKiRet(statsobj.AddCounter(statsCounter.stats, UCHAR_CONSTANT("starvation_protect"), ctrType_IntCtr,
                                CTR_FLAG_RESETTABLE, &statsCounter.ctrStarvationProtect));
    CHKiRet(statsobj.AddCounter(statsCounter.stats, UCHAR_CONSTANT("resource_bytes"), ctrType_IntCtr, CTR_FLAG_NONE,
                                &statsCounter.ctrResourceBytes));
    CHKiRet(statsobj.AddCounter(statsCounter.stats, UCHAR_CONSTANT("resource_rejected"), ctrType_IntCtr,
                                CTR_FLAG_RESETTABLE, &statsCounter.ctrResourceRejected));
    CHKiRet(statsobj.AddCounter(statsCounter.stats, UCHAR_CONSTANT("sessions.timed_out"), ctrType_IntCtr,
                                CTR_FLAG_RESETTABLE, &statsCounter.ctrSessionsTimedOut));
    CHKiRet(statsobj.ConstructFinalize(statsCounter.stats));
ENDmodInit
