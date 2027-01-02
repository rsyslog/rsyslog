/* SPDX-License-Identifier: Apache-2.0 */

/* omelasticsearch.c
 * This is the http://www.elasticsearch.org/ output module.
 *
 * NOTE: read comments in module-template.h for more specifics!
 *
 * Concurrency & Locking:
 * - Each worker owns its curl handles, request buffers and reply; no lock is
 *   needed for them. The action configuration is read-only after startup.
 * - The error file descriptors (errorFile and the dynErrorFile cache) are
 *   shared by all workers and by HUP and are guarded by mutErrFile. Only
 *   writeDataError() and HUP take it. No other lock of this module is taken and
 *   no message is passed to the retry ruleset while it is held.
 * - With retryFailures, a worker handles the items of a reply one by one.
 *   For an item that cannot be retried it calls writeDataError(), so mutErrFile
 *   is taken per item and records of different workers may alternate.
 * - With retryfailures="on", all workers submit through the one rate limiter
 *   pData->ratelimiter. It keeps the last message for the repeated-message
 *   reduction, so newActInst() puts it into thread-safe mode before any worker
 *   exists. ratelimit_t->mut then guards that state.
 *
 * Copyright 2011 Nathan Scott.
 * Copyright 2009-2022 Rainer Gerhards and Adiscon GmbH.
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
#include "rsyslog.h"
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <memory.h>
#include <string.h>
#include <strings.h>
#include <curl/curl.h>
#include <curl/easy.h>
#include <assert.h>
#include <signal.h>
#include <errno.h>
#include <time.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <limits.h>
#if defined(__FreeBSD__)
    #include <unistd.h>
#endif
#include <json.h>
#include "conf.h"
#include "syslogd-types.h"
#include "srUtils.h"
#include "template.h"
#include "module-template.h"
#include "errmsg.h"
#include "statsobj.h"
#include "cfsysline.h"
#include "unicode-helper.h"
#include "obj-types.h"
#include "ratelimit.h"
#include "ruleset.h"
#include "dynafile_path.h"

#ifndef O_LARGEFILE
    #define O_LARGEFILE 0
#endif

MODULE_TYPE_OUTPUT;
MODULE_TYPE_NOKEEP;
MODULE_CNFNAME("omelasticsearch")

/* internal structures */
DEF_OMOD_STATIC_DATA;
DEFobjCurrIf(statsobj) DEFobjCurrIf(prop) DEFobjCurrIf(ruleset)

    statsobj_t *indexStats;
STATSCOUNTER_DEF(indexSubmit, mutIndexSubmit)
STATSCOUNTER_DEF(indexHTTPFail, mutIndexHTTPFail)
STATSCOUNTER_DEF(indexHTTPReqFail, mutIndexHTTPReqFail)
STATSCOUNTER_DEF(checkConnFail, mutCheckConnFail)
STATSCOUNTER_DEF(indexESFail, mutIndexESFail)
STATSCOUNTER_DEF(indexSuccess, mutIndexSuccess)
STATSCOUNTER_DEF(indexBadResponse, mutIndexBadResponse)
STATSCOUNTER_DEF(indexDuplicate, mutIndexDuplicate)
STATSCOUNTER_DEF(indexBadArgument, mutIndexBadArgument)
STATSCOUNTER_DEF(indexBulkRejection, mutIndexBulkRejection)
STATSCOUNTER_DEF(indexOtherResponse, mutIndexOtherResponse)
STATSCOUNTER_DEF(rebinds, mutRebinds)
STATSCOUNTER_DEF(indexRequestCount, mutIndexRequestCount)
STATSCOUNTER_DEF(indexRequestTimeMs, mutIndexRequestTimeMs)
STATSCOUNTER_DEF(indexRequestTimeMsMin, mutIndexRequestTimeMsMin)
STATSCOUNTER_DEF(indexRequestTimeMsMax, mutIndexRequestTimeMsMax)

static prop_t *pInputName = NULL;

/*
 * Keep the request-duration summary lock-free. The statistics subsystem
 * deliberately permits a scrape/reset race, and these compare-and-swap loops
 * preserve that best-effort behavior without serializing output workers.
 * A value of zero marks an empty reporting interval, so callers clamp an
 * observed duration to at least one millisecond before calling this helper.
 */
static inline void updateRequestDurationStats(const uint64_t duration_ms) {
    uint64_t old_value;

    STATSCOUNTER_INC(indexRequestCount, mutIndexRequestCount);
    STATSCOUNTER_ADD(indexRequestTimeMs, mutIndexRequestTimeMs, duration_ms);

    old_value = ATOMIC_LOAD_uint64(&indexRequestTimeMsMin, &mutIndexRequestTimeMsMin);
    while ((old_value == 0 || duration_ms < old_value) &&
           !ATOMIC_CAS_uint64(&indexRequestTimeMsMin, old_value, duration_ms, &mutIndexRequestTimeMsMin)) {
        old_value = ATOMIC_LOAD_uint64(&indexRequestTimeMsMin, &mutIndexRequestTimeMsMin);
    }

    old_value = ATOMIC_LOAD_uint64(&indexRequestTimeMsMax, &mutIndexRequestTimeMsMax);
    while (duration_ms > old_value &&
           !ATOMIC_CAS_uint64(&indexRequestTimeMsMax, old_value, duration_ms, &mutIndexRequestTimeMsMax)) {
        old_value = ATOMIC_LOAD_uint64(&indexRequestTimeMsMax, &mutIndexRequestTimeMsMax);
    }
}

#define META_STRT "{\"index\":{\"_index\": \""
#define META_STRT_CREATE "{\"create\":{" /* \"_index\": \" */
#define META_IX "\"_index\": \""
#define META_TYPE "\",\"_type\":\""
#define META_PIPELINE "\",\"pipeline\":\""
#define META_PARENT "\",\"_parent\":\""
#define META_ID "\", \"_id\":\""
#define META_END "\"}}\n"
#define META_END_NOQUOTE " }}\n"

typedef enum {
    ES_WRITE_INDEX,
    ES_WRITE_CREATE,
    ES_WRITE_UPDATE, /* not supported */
    ES_WRITE_UPSERT /* not supported */
} es_write_ops_t;

#define OMES_PLATFORM_UNKNOWN 0
#define OMES_PLATFORM_ELASTICSEARCH 1
#define OMES_PLATFORM_OPENSEARCH 2

#define WRKR_DATA_TYPE_ES 0xBADF0001

#define DEFAULT_REBIND_INTERVAL -1

/** Default search type is left unset so that bulk metadata omits `_type`,
 * but requests still fall back to the typeless endpoint (`/_doc`).
 */
#define OMES_SEARCHTYPE_DEFAULT NULL

/* REST API for elasticsearch hits this URL:
 * http://<hostName>:<restPort>/<searchIndex>/<searchType>
 */
/* bulk API uses /_bulk */
typedef struct curl_slist HEADER;

#define DFLT_DYN_ERRFILE_CACHE_SIZE 10
#define MAX_DYN_ERRFILE_CACHE_SIZE 1000

/* one open file of the dynErrorFile cache */
typedef struct errFileCacheEntry_s {
    uchar *name; /* rendered file name, NULL if the slot is unused */
    int fd;
    uint64_t lastUsed; /* LRU clock value of last use */
} errFileCacheEntry_t;

typedef struct instanceConf_s {
    int defaultPort;
    int fdErrFile; /* error file fd or -1 if not open */
    pthread_mutex_t mutErrFile;
    uchar **serverBaseUrls;
    int numServers;
    long healthCheckTimeout;
    long indexTimeout;
    uchar *uid;
    uchar *pwd;
    uchar *authBuf;
    uchar *apiKey;
    uchar *apiKeyHeader;
    uchar *searchIndex;
    uchar *searchType;
    uchar *pipelineName;
    sbool skipPipelineIfEmpty;
    uchar *parent;
    uchar *tplName;
    uchar *timeout;
    uchar *bulkId;
    uchar *errorFile; /* file name, or template name if dynErrorFile is set */
    sbool dynErrorFile;
    int dynErrorFileCacheSize;
    uchar *errFileBasePath; /* normalized fixed leading directory of the dynErrorFile template */
    errFileCacheEntry_t *errFileCache; /* dynErrorFile open files, guarded by mutErrFile */
    uint64_t errFileCacheClock; /* LRU clock, guarded by mutErrFile */
    int esVersion;
    int detectedMajorVersion;
    int detectedMinorVersion;
    int detectedPatchVersion;
    uchar *detectedVersionString;
    int targetPlatform;
    sbool errorOnly;
    sbool interleaved;
    sbool dynSrchIdx;
    sbool dynSrchType;
    sbool dynParent;
    sbool dynBulkId;
    sbool dynPipelineName;
    sbool bulkmode;
    int iNumTpls;
    size_t maxbytes;
    sbool useHttps;
    sbool allowUnsignedCerts;
    sbool skipVerifyHost;
    uchar *caCertFile;
    uchar *myCertFile;
    uchar *myPrivKeyFile;
    uchar *tlsVersion; /* tls.tlsversion       → CURLOPT_SSLVERSION    */
    uchar *tlsCipherSuites; /* tls.ciphersuites      → CURLOPT_TLS13_CIPHERS */
    uchar *tlsKeyExchangeGroups; /* tls.keyexchangegroups → CURLOPT_SSL_EC_CURVES */
    es_write_ops_t writeOperation;
    sbool retryFailures;
    int ratelimitInterval;
    int ratelimitBurst;
    uchar *pszRatelimitName;
    /* for retries */
    ratelimit_t *ratelimiter;
    uchar *retryRulesetName;
    ruleset_t *retryRuleset;
    int rebindInterval;
    struct instanceConf_s *next;
} instanceData;

struct modConfData_s {
    rsconf_t *pConf; /* our overall config object */
    instanceConf_t *root, *tail;
};
static modConfData_t *loadModConf = NULL; /* modConf ptr to use for the current load process */

typedef struct wrkrInstanceData {
    PTR_ASSERT_DEF
    instanceData *pData;
    int serverIndex;
    int replyLen;
    size_t replyBufLen;
    char *reply;
    long httpStatusCode; /* http status code of response */
    CURL *curlCheckConnHandle; /* libcurl session handle for checking the server connection */
    CURL *curlPostHandle; /* libcurl session handle for posting data to the server */
    HEADER *curlHeader; /* json POST request info */
    uchar *restURL; /* last used URL for error reporting */
    struct {
        es_str_t *data;
        int nmemb; /* number of messages in batch (for statistics counting) */
        uchar *currTpl1;
        uchar *currTpl2;
        uchar *errFile; /* rendered dynErrorFile name shared by all batch members */
    } batch;
    const uchar *currErrFile; /* dynErrorFile name of the request being processed */
    int nOperations; /* counter used with rebindInterval */
} wrkrInstanceData_t;

/* tables for interfacing with the v6 config system */
/* action (instance) parameters */
static struct cnfparamdescr actpdescr[] = {{"server", eCmdHdlrArray, 0},
                                           {"serverport", eCmdHdlrInt, 0},
                                           {"healthchecktimeout", eCmdHdlrInt, 0},
                                           {"indextimeout", eCmdHdlrInt, 0},
                                           {"uid", eCmdHdlrGetWord, 0},
                                           {"pwd", eCmdHdlrGetWord, 0},
                                           {"apikey", eCmdHdlrGetWord, 0},
                                           {"searchindex", eCmdHdlrGetWord, 0},
                                           {"searchtype", eCmdHdlrGetWord, 0},
                                           {"pipelinename", eCmdHdlrGetWord, 0},
                                           {"skippipelineifempty", eCmdHdlrBinary, 0},
                                           {"parent", eCmdHdlrGetWord, 0},
                                           {"dynsearchindex", eCmdHdlrBinary, 0},
                                           {"dynsearchtype", eCmdHdlrBinary, 0},
                                           {"dynparent", eCmdHdlrBinary, 0},
                                           {"bulkmode", eCmdHdlrBinary, 0},
                                           {"maxbytes", eCmdHdlrSize, 0},
                                           {"asyncrepl", eCmdHdlrGoneAway, 0},
                                           {"usehttps", eCmdHdlrBinary, 0},
                                           {"timeout", eCmdHdlrGetWord, 0},
                                           {"errorfile", eCmdHdlrGetWord, 0},
                                           {"dynerrorfile", eCmdHdlrBinary, 0},
                                           {"dynerrorfilecachesize", eCmdHdlrPositiveInt, 0},
                                           {"erroronly", eCmdHdlrBinary, 0},
                                           {"interleaved", eCmdHdlrBinary, 0},
                                           {"template", eCmdHdlrGetWord, 0},
                                           {"dynbulkid", eCmdHdlrBinary, 0},
                                           {"dynpipelinename", eCmdHdlrBinary, 0},
                                           {"bulkid", eCmdHdlrGetWord, 0},
                                           {"allowunsignedcerts", eCmdHdlrBinary, 0},
                                           {"skipverifyhost", eCmdHdlrBinary, 0},
                                           {"tls.cacert", eCmdHdlrString, 0},
                                           {"tls.mycert", eCmdHdlrString, 0},
                                           {"tls.myprivkey", eCmdHdlrString, 0},
                                           {"tls.tlsversion", eCmdHdlrString, 0},
                                           {"tls.ciphersuites", eCmdHdlrString, 0},
                                           {"tls.keyexchangegroups", eCmdHdlrString, 0},
                                           {"writeoperation", eCmdHdlrGetWord, 0},
                                           {"retryfailures", eCmdHdlrBinary, 0},
                                           {"ratelimit.interval", eCmdHdlrInt, 0},
                                           {"ratelimit.burst", eCmdHdlrInt, 0},
                                           {"ratelimit.name", eCmdHdlrString, 0},
                                           {"retryruleset", eCmdHdlrString, 0},
                                           {"rebindinterval", eCmdHdlrInt, 0},
                                           {"esversion.major", eCmdHdlrPositiveInt, 0}};
static struct cnfparamblk actpblk = {CNFPARAMBLK_VERSION, sizeof(actpdescr) / sizeof(struct cnfparamdescr), actpdescr};

static rsRetVal ATTR_NONNULL() curlSetup(wrkrInstanceData_t *pWrkrData);
static void ATTR_NONNULL() curlSetupTlsOptions(instanceData *const pData, CURL *const handle);
static rsRetVal ATTR_NONNULL() detectTargetPlatformAndVersion(instanceData *const pData);
static rsRetVal ATTR_NONNULL() applyVersionRequirements(instanceData *const pData);
static void ATTR_NONNULL() closeDynErrFiles(instanceData *const pData);

BEGINcreateInstance
    CODESTARTcreateInstance;
    int r;
    pData->fdErrFile = -1;
    if ((r = pthread_mutex_init(&pData->mutErrFile, NULL)) != 0) {
        LogError(r, RS_RET_ERR,
                 "omelasticsearch: cannot create "
                 "error file mutex, failing this action");
        ABORT_FINALIZE(RS_RET_ERR);
    }
    pData->caCertFile = NULL;
    pData->myCertFile = NULL;
    pData->myPrivKeyFile = NULL;
    pData->ratelimiter = NULL;
    pData->retryRulesetName = NULL;
    pData->retryRuleset = NULL;
    pData->rebindInterval = DEFAULT_REBIND_INTERVAL;
    pData->esVersion = 0;
finalize_it:
ENDcreateInstance

BEGINcreateWrkrInstance
    CODESTARTcreateWrkrInstance;
    PTR_ASSERT_SET_TYPE(pWrkrData, WRKR_DATA_TYPE_ES);
    pWrkrData->curlHeader = NULL;
    pWrkrData->curlPostHandle = NULL;
    pWrkrData->curlCheckConnHandle = NULL;
    pWrkrData->serverIndex = 0;
    pWrkrData->restURL = NULL;
    if (pData->bulkmode) {
        pWrkrData->batch.currTpl1 = NULL;
        pWrkrData->batch.currTpl2 = NULL;
        pWrkrData->batch.errFile = NULL;
        if ((pWrkrData->batch.data = es_newStr(1024)) == NULL) {
            LogError(0, RS_RET_OUT_OF_MEMORY,
                     "omelasticsearch: error creating batch string "
                     "turned off bulk mode\n");
            pData->bulkmode = 0; /* at least it works */
        }
    }
    pWrkrData->currErrFile = NULL;
    pWrkrData->nOperations = 0;
    pWrkrData->reply = NULL;
    pWrkrData->replyLen = 0;
    pWrkrData->replyBufLen = 0;
    pWrkrData->httpStatusCode = 0;
    iRet = curlSetup(pWrkrData);
ENDcreateWrkrInstance

BEGINisCompatibleWithFeature
    CODESTARTisCompatibleWithFeature;
    if (eFeat == sFEATURERepeatedMsgReduction) iRet = RS_RET_OK;
ENDisCompatibleWithFeature

BEGINfreeInstance
    int i;
    CODESTARTfreeInstance;
    if (pData->fdErrFile != -1) close(pData->fdErrFile);
    closeDynErrFiles(pData);
    free(pData->errFileCache);
    free(pData->errFileBasePath);

    if (loadModConf != NULL) {
        /* we keep our instances in our own internal list - this also
         * means we need to cleanup that list, else we cause grief.
         */
        instanceData *prev = NULL;
        for (instanceData *inst = loadModConf->root; inst != NULL; inst = inst->next) {
            if (inst == pData) {
                if (loadModConf->tail == inst) {
                    loadModConf->tail = prev;
                }
                if (prev != NULL) {
                    prev->next = inst->next;
                } else {
                    loadModConf->root = inst->next;
                }
                /* no need to correct inst back to prev - we exit now! */
                break;
            } else {
                prev = inst;
            }
        }
    }

    pthread_mutex_destroy(&pData->mutErrFile);
    for (i = 0; i < pData->numServers; ++i) free(pData->serverBaseUrls[i]);
    free(pData->serverBaseUrls);
    free(pData->uid);
    free(pData->pwd);
    free(pData->authBuf);
    free(pData->apiKey);
    free(pData->apiKeyHeader);
    free(pData->searchIndex);
    free(pData->searchType);
    free(pData->pipelineName);
    free(pData->parent);
    free(pData->tplName);
    free(pData->timeout);
    free(pData->errorFile);
    free(pData->bulkId);
    free(pData->caCertFile);
    free(pData->myCertFile);
    free(pData->myPrivKeyFile);
    free(pData->tlsVersion);
    free(pData->tlsCipherSuites);
    free(pData->tlsKeyExchangeGroups);
    free(pData->retryRulesetName);
    free(pData->detectedVersionString);
    if (pData->ratelimiter != NULL) ratelimitDestruct(pData->ratelimiter);
    free(pData->pszRatelimitName);
ENDfreeInstance

BEGINfreeWrkrInstance
    CODESTARTfreeWrkrInstance;
    if (pWrkrData->curlHeader != NULL) {
        curl_slist_free_all(pWrkrData->curlHeader);
        pWrkrData->curlHeader = NULL;
    }
    if (pWrkrData->curlCheckConnHandle != NULL) {
        curl_easy_cleanup(pWrkrData->curlCheckConnHandle);
        pWrkrData->curlCheckConnHandle = NULL;
    }
    if (pWrkrData->curlPostHandle != NULL) {
        curl_easy_cleanup(pWrkrData->curlPostHandle);
        pWrkrData->curlPostHandle = NULL;
    }
    if (pWrkrData->restURL != NULL) {
        free(pWrkrData->restURL);
        pWrkrData->restURL = NULL;
    }
    es_deleteStr(pWrkrData->batch.data);
    free(pWrkrData->batch.errFile);
    free(pWrkrData->reply);
ENDfreeWrkrInstance

BEGINdbgPrintInstInfo
    int i;
    CODESTARTdbgPrintInstInfo;
    dbgprintf("omelasticsearch\n");
    dbgprintf("\ttemplate='%s'\n", pData->tplName);
    dbgprintf("\tnumServers=%d\n", pData->numServers);
    dbgprintf("\thealthCheckTimeout=%lu\n", pData->healthCheckTimeout);
    dbgprintf("\tindexTimeout=%lu\n", pData->indexTimeout);
    dbgprintf("\tserverBaseUrls=");
    for (i = 0; i < pData->numServers; ++i) dbgprintf("%c'%s'", i == 0 ? '[' : ' ', pData->serverBaseUrls[i]);
    dbgprintf("]\n");
    dbgprintf("\tdefaultPort=%d\n", pData->defaultPort);
    dbgprintf("\tuid='%s'\n", pData->uid == NULL ? (uchar *)"(not configured)" : pData->uid);
    dbgprintf("\tapikey=%s\n", pData->apiKey == NULL ? "(not configured)" : "(redacted)");
    dbgprintf("\tpwd=(%sconfigured)\n", pData->pwd == NULL ? "not " : "");
    dbgprintf("\tsearch index='%s'\n", pData->searchIndex == NULL ? (uchar *)"(not configured)" : pData->searchIndex);
    dbgprintf("\tsearch type='%s'\n", pData->searchType == NULL ? (uchar *)"(not configured)" : pData->searchType);
    dbgprintf("\tpipeline name='%s'\n", pData->pipelineName);
    dbgprintf("\tdynamic pipeline name=%d\n", pData->dynPipelineName);
    dbgprintf("\tskipPipelineIfEmpty=%d\n", pData->skipPipelineIfEmpty);
    dbgprintf("\tparent='%s'\n", pData->parent);
    dbgprintf("\ttimeout='%s'\n", pData->timeout);
    dbgprintf("\tdynamic search index=%d\n", pData->dynSrchIdx);
    dbgprintf("\tdynamic search type=%d\n", pData->dynSrchType);
    dbgprintf("\tdynamic parent=%d\n", pData->dynParent);
    dbgprintf("\tuse https=%d\n", pData->useHttps);
    dbgprintf("\tbulkmode=%d\n", pData->bulkmode);
    dbgprintf("\tmaxbytes=%zu\n", pData->maxbytes);
    dbgprintf("\tallowUnsignedCerts=%d\n", pData->allowUnsignedCerts);
    dbgprintf("\tskipVerifyHost=%d\n", pData->skipVerifyHost);
    dbgprintf("\terrorfile='%s'\n", pData->errorFile == NULL ? (uchar *)"(not configured)" : pData->errorFile);
    dbgprintf("\tdynErrorFile=%d\n", pData->dynErrorFile);
    dbgprintf("\tdynErrorFileCacheSize=%d\n", pData->dynErrorFileCacheSize);
    dbgprintf("\terroronly=%d\n", pData->errorOnly);
    dbgprintf("\tinterleaved=%d\n", pData->interleaved);
    dbgprintf("\tdynbulkid=%d\n", pData->dynBulkId);
    dbgprintf("\tbulkid='%s'\n", pData->bulkId);
    dbgprintf("\ttls.cacert='%s'\n", pData->caCertFile);
    dbgprintf("\ttls.mycert='%s'\n", pData->myCertFile);
    dbgprintf("\ttls.myprivkey='%s'\n", pData->myPrivKeyFile);
    dbgprintf("\twriteoperation='%d'\n", pData->writeOperation);
    dbgprintf("\tretryfailures='%d'\n", pData->retryFailures);
    dbgprintf("\tratelimit.interval='%u'\n", pData->ratelimitInterval);
    dbgprintf("\tratelimit.burst='%u'\n", pData->ratelimitBurst);
    dbgprintf("\trebindinterval='%d'\n", pData->rebindInterval);
    dbgprintf("\ttargetPlatform='%d'\n", pData->targetPlatform);
    dbgprintf("\tdetectedVersion='%s'\n",
              pData->detectedVersionString == NULL ? (uchar *)"(unknown)" : pData->detectedVersionString);
ENDdbgPrintInstInfo


/* elasticsearch POST result string ... useful for debugging */
static size_t curlResult(void *const ptr, const size_t size, const size_t nmemb, void *const userdata) {
    const char *const p = (const char *)ptr;
    wrkrInstanceData_t *const pWrkrData = (wrkrInstanceData_t *)userdata;
    char *buf;
    const size_t size_add = size * nmemb;
    size_t newlen;
    PTR_ASSERT_CHK(pWrkrData, WRKR_DATA_TYPE_ES);
    newlen = pWrkrData->replyLen + size_add;
    if (newlen + 1 > pWrkrData->replyBufLen) {
        if ((buf = realloc(pWrkrData->reply, pWrkrData->replyBufLen + size_add + 1)) == NULL) {
            LogError(errno, RS_RET_ERR, "omelasticsearch: realloc failed in curlResult");
            return 0; /* abort due to failure */
        }
        pWrkrData->replyBufLen += size_add + 1;
        pWrkrData->reply = buf;
    }
    memcpy(pWrkrData->reply + pWrkrData->replyLen, p, size_add);
    pWrkrData->replyLen = newlen;
    return size_add;
}

/* Build basic URL part, which includes hostname and port as follows:
 * http://hostname:port/ based on a server param
 * Newly creates a cstr for this purpose.
 * Note: serverParam MUST NOT end in '/' (caller must strip if it exists)
 */
static rsRetVal computeBaseUrl(const char *const serverParam,
                               const int defaultPort,
                               const sbool useHttps,
                               uchar **baseUrl) {
#define SCHEME_HTTPS "https://"
#define SCHEME_HTTP "http://"

    char portBuf[64];
    int r = 0;
    const char *host = serverParam;
    DEFiRet;

    assert(serverParam[strlen(serverParam) - 1] != '/');

    es_str_t *urlBuf = es_newStr(256);
    if (urlBuf == NULL) {
        LogError(0, RS_RET_OUT_OF_MEMORY, "omelasticsearch: failed to allocate es_str urlBuf in computeBaseUrl");
        ABORT_FINALIZE(RS_RET_ERR);
    }

    /* Find where the hostname/ip of the server starts. If the scheme is not specified
      in the uri, start the buffer with a scheme corresponding to the useHttps parameter.
    */
    if (strcasestr(serverParam, SCHEME_HTTP))
        host = serverParam + strlen(SCHEME_HTTP);
    else if (strcasestr(serverParam, SCHEME_HTTPS))
        host = serverParam + strlen(SCHEME_HTTPS);
    else
        r = useHttps ? es_addBuf(&urlBuf, SCHEME_HTTPS, sizeof(SCHEME_HTTPS) - 1)
                     : es_addBuf(&urlBuf, SCHEME_HTTP, sizeof(SCHEME_HTTP) - 1);

    if (r == 0) r = es_addBuf(&urlBuf, (char *)serverParam, strlen(serverParam));
    /* Append serverport unless the server string already contains an explicit port. */
    if (r == 0) {
        int has_port = 0;
        if (host[0] == '[') {
            /* IPv6 bracket notation: port would appear after ']' */
            const char *bracket_end = strchr(host, ']');
            if (bracket_end && strchr(bracket_end, ':')) has_port = 1;
        } else {
            if (strchr(host, ':')) has_port = 1;
        }
        if (!has_port) {
            snprintf(portBuf, sizeof(portBuf), ":%d", defaultPort);
            r = es_addBuf(&urlBuf, portBuf, strlen(portBuf));
        }
    }
    if (r == 0) r = es_addChar(&urlBuf, '/');
    if (r == 0) *baseUrl = (uchar *)es_str2cstr(urlBuf, NULL);

    if (r != 0 || baseUrl == NULL) {
        LogError(0, RS_RET_ERR, "omelasticsearch: error occurred computing baseUrl from server %s", serverParam);
        ABORT_FINALIZE(RS_RET_ERR);
    }
finalize_it:
    if (urlBuf) {
        es_deleteStr(urlBuf);
    }
    RETiRet;
}

/**
 * @brief Accumulates HTTP response data while probing the cluster version.
 *
 * cURL delivers the payload piecemeal, so we resize the buffer on demand
 * before handing the full string to the JSON parser.
 */
struct versionDetectBuffer {
    char *data;
    size_t len;
};

/* Keep startup platform probes bounded: root endpoint metadata is tiny JSON. */
#define ES_VERSION_DETECT_MAX_RESPONSE (1024U * 1024U)

/**
 * @brief cURL write callback used during platform/version detection.
 *
 * @param[in] ptr    Chunk of bytes provided by libcurl.
 * @param[in] size   Size of each element in @p ptr.
 * @param[in] nmemb  Number of elements in @p ptr.
 * @param[in] userdata  Pointer to the accumulation buffer.
 *
 * @return Number of bytes consumed when the append succeeds, or 0 when an
 *         allocation failure should abort the transfer.
 */
static size_t ATTR_NONNULL(1, 4)
    curlVersionResult(void *const ptr, const size_t size, const size_t nmemb, void *const userdata) {
    struct versionDetectBuffer *const buffer = (struct versionDetectBuffer *)userdata;
    size_t size_add;
    size_t newlen;
    char *tmp;

    if (size == 0 || nmemb == 0) return 0;
    if (nmemb > SIZE_MAX / size) {
        LogError(0, RS_RET_ERR, "omelasticsearch: platform detection response size overflow");
        return 0;
    }
    size_add = size * nmemb;
    if (buffer->len > SIZE_MAX - size_add) {
        LogError(0, RS_RET_ERR, "omelasticsearch: platform detection response size overflow");
        return 0;
    }
    newlen = buffer->len + size_add;
    if (newlen > ES_VERSION_DETECT_MAX_RESPONSE) {
        LogError(0, RS_RET_ERR, "omelasticsearch: platform detection response exceeded %u-byte limit",
                 (unsigned)ES_VERSION_DETECT_MAX_RESPONSE);
        return 0;
    }

    tmp = realloc(buffer->data, newlen + 1);
    if (tmp == NULL) {
        LogError(errno, RS_RET_OUT_OF_MEMORY, "omelasticsearch: realloc failed in curlVersionResult");
        return 0;
    }

    memcpy(tmp + buffer->len, ptr, size_add);
    buffer->data = tmp;
    buffer->len = newlen;
    buffer->data[buffer->len] = '\0';

    return size_add;
}

/**
 * @brief Parses a dotted version string into individual numeric components.
 *
 * Missing minor or patch components default to zero so we can safely compare
 * versions such as "8" and "8.12" alike.
 *
 * @param[in]  version  NUL-terminated major[.minor[.patch]] string.
 * @param[out] major    Parsed major version component.
 * @param[out] minor    Parsed minor version component (defaults to 0).
 * @param[out] patch    Parsed patch version component (defaults to 0).
 *
 * @retval RS_RET_OK             All components parsed successfully.
 * @retval RS_RET_CONFIG_ERROR   The version string is missing or malformed.
 */
static rsRetVal ATTR_NONNULL(2, 3, 4)
    parseVersionString(const char *const version, int *const major, int *const minor, int *const patch) {
    const char *cursor;
    char *endptr;
    long parsed;
    DEFiRet;

    if (version == NULL) {
        LogError(0, RS_RET_CONFIG_ERROR, "omelasticsearch: server response missing version number");
        ABORT_FINALIZE(RS_RET_CONFIG_ERROR);
    }

    errno = 0;
    parsed = strtol(version, &endptr, 10);
    if (errno == ERANGE || parsed < 0 || parsed > INT_MAX) {
        LogError(errno, RS_RET_CONFIG_ERROR, "omelasticsearch: version component is out of range in '%s'", version);
        ABORT_FINALIZE(RS_RET_CONFIG_ERROR);
    }
    if (endptr == version) {
        LogError(0, RS_RET_CONFIG_ERROR,
                 "omelasticsearch: unable to parse version string '%s' (missing major component)", version);
        ABORT_FINALIZE(RS_RET_CONFIG_ERROR);
    }
    *major = (int)parsed;

    int *components[] = {minor, patch};
    *minor = 0;
    *patch = 0;
    for (int idx = 0; idx < 2 && *endptr == '.'; ++idx) {
        cursor = endptr + 1;
        errno = 0;
        parsed = strtol(cursor, &endptr, 10);
        if (errno == ERANGE || parsed < 0 || parsed > INT_MAX) {
            LogError(errno, RS_RET_CONFIG_ERROR, "omelasticsearch: version component is out of range in '%s'", version);
            ABORT_FINALIZE(RS_RET_CONFIG_ERROR);
        }
        if (endptr != cursor) {
            *components[idx] = (int)parsed;
        }
    }

finalize_it:
    RETiRet;
}

/**
 * @brief Applies compatibility rules that depend on the selected cluster version.
 *
 * Versions older than 8 still require an explicit default index name and forbid
 * certain write operations without a `bulkid`. Later versions leave the
 * administrator's choices untouched.
 *
 * @param[in,out] pData  Instance configuration updated in place.
 *
 * @retval RS_RET_OK            Compatibility checks passed.
 * @retval RS_RET_OUT_OF_MEMORY Memory allocation failed while setting defaults.
 * @retval RS_RET_CONFIG_ERROR  Legacy configuration is missing required fields.
 */
static rsRetVal ATTR_NONNULL() applyVersionRequirements(instanceData *const pData) {
    DEFiRet;

    if (pData->esVersion < 8) {
        if (pData->searchIndex == NULL) {
            pData->searchIndex = (uchar *)strdup("system");
            if (pData->searchIndex == NULL) {
                LogError(errno, RS_RET_OUT_OF_MEMORY,
                         "omelasticsearch: failed to allocate default search index for legacy clusters");
                ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
            }
        }

        if ((pData->writeOperation != ES_WRITE_INDEX) && (pData->bulkId == NULL)) {
            LogError(0, RS_RET_CONFIG_ERROR,
                     "omelasticsearch: writeoperation '%d' requires bulkid for Elasticsearch versions < 8",
                     pData->writeOperation);
            ABORT_FINALIZE(RS_RET_CONFIG_ERROR);
        }
    }

finalize_it:
    RETiRet;
}

/**
 * @brief Parses the root response document to capture version metadata.
 *
 * The routine persists the detected semantic version, infers whether we are
 * talking to Elasticsearch or OpenSearch, and overrides user-provided
 * `esversion` settings when necessary.
 *
 * @param[in,out] pData     Instance configuration that stores the detection
 *                          results.
 * @param[in]     payload   Raw JSON payload returned by the server.
 * @param[in]     serverUrl URL that produced the payload (used for logging).
 *
 * @retval RS_RET_OK             Detection succeeded and the instance data was updated.
 * @retval RS_RET_CONFIG_ERROR   JSON payload is invalid or missing required fields.
 * @retval RS_RET_OUT_OF_MEMORY  Memory allocation failed while storing metadata.
 */
static rsRetVal ATTR_NONNULL(1, 2, 3)
    updateDetectedPlatform(instanceData *const pData, const char *const payload, const char *const serverUrl) {
    fjson_object *root = NULL;
    fjson_object *version = NULL;
    fjson_object *field = NULL;
    const char *number = NULL;
    const char *distribution = NULL;
    const char *tagline = NULL;
    int major = -1;
    int minor = 0;
    int patch = 0;
    sbool isOpenSearch = 0;
    DEFiRet;

    root = fjson_tokener_parse(payload);
    if (root == NULL) {
        LogError(0, RS_RET_CONFIG_ERROR, "omelasticsearch: unable to parse platform detection response");
        ABORT_FINALIZE(RS_RET_CONFIG_ERROR);
    }

    if (!fjson_object_object_get_ex(root, "version", &version) || version == NULL) {
        LogError(0, RS_RET_CONFIG_ERROR, "omelasticsearch: platform detection response missing version object");
        ABORT_FINALIZE(RS_RET_CONFIG_ERROR);
    }

    if (fjson_object_object_get_ex(version, "number", &field)) {
        number = fjson_object_get_string(field);
    }
    if (fjson_object_object_get_ex(version, "distribution", &field)) {
        distribution = fjson_object_get_string(field);
    }
    if (fjson_object_object_get_ex(root, "tagline", &field)) {
        tagline = fjson_object_get_string(field);
    }

    CHKiRet(parseVersionString(number, &major, &minor, &patch));

    if (distribution != NULL && strcasecmp(distribution, "opensearch") == 0) {
        isOpenSearch = 1;
    } else if (tagline != NULL && strcasestr(tagline, "opensearch") != NULL) {
        isOpenSearch = 1;
    }

    free(pData->detectedVersionString);
    pData->detectedVersionString = NULL;
    if (number != NULL) {
        pData->detectedVersionString = (uchar *)strdup(number);
        if (pData->detectedVersionString == NULL) {
            LogError(errno, RS_RET_OUT_OF_MEMORY, "omelasticsearch: strdup failed for version string");
            ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
        }
    }

    pData->detectedMajorVersion = major;
    pData->detectedMinorVersion = minor;
    pData->detectedPatchVersion = patch;
    pData->targetPlatform = isOpenSearch ? OMES_PLATFORM_OPENSEARCH : OMES_PLATFORM_ELASTICSEARCH;

    const int previousMajor = pData->esVersion;
    pData->esVersion = major;
    if (previousMajor != 0 && previousMajor != major) {
        LogMsg(0, RS_RET_OK, LOG_NOTICE,
               "omelasticsearch: overriding configured esversion.major %d with detected value %d", previousMajor,
               major);
    }

    LogMsg(0, RS_RET_OK, LOG_INFO, "omelasticsearch: detected %s version %s at %s",
           isOpenSearch ? "OpenSearch" : "Elasticsearch", number == NULL ? "(unknown)" : number, serverUrl);

finalize_it:
    if (root != NULL) fjson_object_put(root);
    RETiRet;
}

/**
 * @brief Contacts each configured server to determine the target platform/version.
 *
 * The probe issues a lightweight HTTP GET against the base URL, collects the
 * JSON greeting, and defers to updateDetectedPlatform() for parsing. Detection
 * failures are non-fatal so the action can still start with conservative
 * defaults.
 *
 * @param[in,out] pData  Instance configuration providing server list and
 *                       receiving detection results.
 *
 * @retval RS_RET_OK             Detection completed (results may remain unknown).
 * @retval RS_RET_OUT_OF_MEMORY  Failed to allocate cURL handles or buffers.
 */
static rsRetVal ATTR_NONNULL() detectTargetPlatformAndVersion(instanceData *const pData) {
    CURL *curl = NULL;
    struct curl_slist *headers = NULL;
    struct versionDetectBuffer buffer;
    char errbuf[CURL_ERROR_SIZE];
    sbool detected = 0;
    DEFiRet;

    if (pData->serverBaseUrls == NULL || pData->numServers <= 0) {
        LogMsg(0, RS_RET_OK, LOG_WARNING, "omelasticsearch: skipping platform detection (no servers configured)");
        goto finalize_it;
    }

    for (int i = 0; i < pData->numServers; ++i) {
        buffer.data = NULL;
        buffer.len = 0;
        errbuf[0] = '\0';

        curl = curl_easy_init();
        if (curl == NULL) {
            LogError(0, RS_RET_OUT_OF_MEMORY, "omelasticsearch: curl_easy_init failed for platform detection");
            ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
        }

        const char *const serverUrl = (const char *)pData->serverBaseUrls[i];

        curl_easy_setopt(curl, CURLOPT_URL, serverUrl);
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, pData->healthCheckTimeout);
        curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errbuf);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlVersionResult);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &buffer);
        curlSetupTlsOptions(pData, curl);
        if (pData->authBuf != NULL) {
            curl_easy_setopt(curl, CURLOPT_USERPWD, pData->authBuf);
            curl_easy_setopt(curl, CURLOPT_PROXYAUTH, CURLAUTH_ANY);
        }
        if (pData->apiKeyHeader != NULL) {
            headers = curl_slist_append(NULL, (const char *)pData->apiKeyHeader);
            if (headers == NULL) {
                LogError(0, RS_RET_OUT_OF_MEMORY, "omelasticsearch: failed to allocate curl header for api key");
                ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
            }
            curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        }
        CURLcode code = curl_easy_perform(curl);
        long status = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
        curl_easy_cleanup(curl);
        curl = NULL;
        if (headers != NULL) {
            curl_slist_free_all(headers);
            headers = NULL;
        }

        if (code == CURLE_OK && status >= 200 && status < 300 && buffer.data != NULL) {
            rsRetVal detectRet = updateDetectedPlatform(pData, buffer.data, serverUrl);
            if (detectRet == RS_RET_OK) {
                detected = 1;
            } else {
                LogMsg(0, detectRet, LOG_WARNING,
                       "omelasticsearch: ignoring platform detection response from %s due to parse errors", serverUrl);
            }
        } else if (code != CURLE_OK) {
            LogMsg(0, RS_RET_ERR, LOG_WARNING, "omelasticsearch: platform detection request to %s failed: %s",
                   serverUrl, errbuf[0] != '\0' ? errbuf : curl_easy_strerror(code));
        } else {
            LogMsg(0, RS_RET_ERR, LOG_WARNING,
                   "omelasticsearch: platform detection request to %s returned HTTP status %ld", serverUrl, status);
        }

        if (buffer.data != NULL) {
            free(buffer.data);
            buffer.data = NULL;
        }

        if (detected) {
            goto finalize_it;
        }
    }

    LogMsg(0, RS_RET_OK, LOG_WARNING,
           "omelasticsearch: unable to detect target platform and version from configured servers");

finalize_it:
    if (curl != NULL) curl_easy_cleanup(curl);
    if (headers != NULL) curl_slist_free_all(headers);
    RETiRet;
}

static inline void incrementServerIndex(wrkrInstanceData_t *pWrkrData) {
    pWrkrData->serverIndex = (pWrkrData->serverIndex + 1) % pWrkrData->pData->numServers;
}


/* checks if connection to ES can be established; also iterates over
 * potential servers to support high availability (HA) feature. If it
 * needs to switch server, will record new one in curl handle.
 */
static rsRetVal ATTR_NONNULL() checkConn(wrkrInstanceData_t *const pWrkrData) {
#define HEALTH_URI "_cat/health"
    CURL *curl;
    CURLcode res;
    es_str_t *urlBuf;
    char *healthUrl = NULL;
    char *serverUrl;
    int i;
    int r;
    DEFiRet;

    pWrkrData->replyLen = 0;
    curl = pWrkrData->curlCheckConnHandle;
    urlBuf = es_newStr(256);
    if (urlBuf == NULL) {
        LogError(0, RS_RET_OUT_OF_MEMORY, "omelasticsearch: unable to allocate buffer for health check uri.");
        ABORT_FINALIZE(RS_RET_SUSPENDED);
    }

    for (i = 0; i < pWrkrData->pData->numServers; ++i) {
        serverUrl = (char *)pWrkrData->pData->serverBaseUrls[pWrkrData->serverIndex];

        es_emptyStr(urlBuf);
        r = es_addBuf(&urlBuf, serverUrl, strlen(serverUrl));
        if (r == 0) r = es_addBuf(&urlBuf, HEALTH_URI, sizeof(HEALTH_URI) - 1);
        if (r == 0) healthUrl = es_str2cstr(urlBuf, NULL);
        if (r != 0 || healthUrl == NULL) {
            LogError(0, RS_RET_OUT_OF_MEMORY, "omelasticsearch: unable to allocate buffer for health check uri.");
            ABORT_FINALIZE(RS_RET_SUSPENDED);
        }

        curl_easy_setopt(curl, CURLOPT_URL, healthUrl);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlResult);
        res = curl_easy_perform(curl);
        free(healthUrl);

        if (res == CURLE_OK) {
            long httpStatus = 0;
            curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpStatus);
            if (httpStatus >= 200 && httpStatus <= 299) {
                DBGPRINTF("omelasticsearch: checkConn %s completed with success on attempt %d\n", serverUrl, i);
                ABORT_FINALIZE(RS_RET_OK);
            }
            DBGPRINTF("omelasticsearch: checkConn %s HTTP status %ld on attempt %d\n", serverUrl, httpStatus, i);
        }

        DBGPRINTF("omelasticsearch: checkConn %s failed on attempt %d: %s\n", serverUrl, i, curl_easy_strerror(res));
        STATSCOUNTER_INC(checkConnFail, mutCheckConnFail);
        incrementServerIndex(pWrkrData);
    }

    LogMsg(0, RS_RET_SUSPENDED, LOG_WARNING, "omelasticsearch: checkConn failed after %d attempts.", i);
    ABORT_FINALIZE(RS_RET_SUSPENDED);

finalize_it:
    if (urlBuf != NULL) es_deleteStr(urlBuf);
    RETiRet;
}


BEGINtryResume
    CODESTARTtryResume;
    DBGPRINTF("omelasticsearch: tryResume called\n");
    iRet = checkConn(pWrkrData);
ENDtryResume


/* get the current index and type for this message */
static void ATTR_NONNULL(1) getIndexTypeAndParent(const instanceData *const pData,
                                                  uchar **const tpls,
                                                  uchar **const srchIndex,
                                                  uchar **const srchType,
                                                  uchar **const parent,
                                                  uchar **const bulkId,
                                                  uchar **const pipelineName) {
    *srchIndex = pData->searchIndex;
    *parent = pData->parent;
    *srchType = pData->searchType;
    *bulkId = pData->bulkId;
    *pipelineName = pData->pipelineName;
    if (tpls == NULL) {
        goto done;
    }

    int iNumTpls = 1;
    if (pData->dynSrchIdx) {
        *srchIndex = tpls[iNumTpls];
        ++iNumTpls;
    }
    if (pData->dynSrchType) {
        *srchType = tpls[iNumTpls];
        ++iNumTpls;
    }
    if (pData->dynParent) {
        *parent = tpls[iNumTpls];
        ++iNumTpls;
    }
    if (pData->dynBulkId) {
        *bulkId = tpls[iNumTpls];
        ++iNumTpls;
    }
    if (pData->dynPipelineName) {
        *pipelineName = tpls[iNumTpls];
        ++iNumTpls;
    }
    /* dynErrorFile, if set, is always the last template, see getErrorFileTplIdx() */

done:
    return;
}


static int ATTR_NONNULL(1) getTemplateCount(const instanceData *const pData) {
    int iNumTpls = 1;
    if (pData->dynSrchIdx) ++iNumTpls;
    if (pData->dynSrchType) ++iNumTpls;
    if (pData->dynParent) ++iNumTpls;
    if (pData->dynBulkId) ++iNumTpls;
    if (pData->dynPipelineName) ++iNumTpls;
    if (pData->dynErrorFile) ++iNumTpls;

    return iNumTpls;
}


/* The dynErrorFile template is always requested last. */
static int ATTR_NONNULL(1) getErrorFileTplIdx(const instanceData *const pData) {
    return getTemplateCount(pData) - 1;
}


/* Bulk metadata values are JSON strings. Dynamic templates may include
 * untrusted message content, so quote, backslash, and control bytes before
 * inserting values into the bulk control line.
 */
static size_t jsonEscapedLen(const uchar *const str) {
    size_t len = 0;

    if (str == NULL) return 0;

    for (const uchar *p = str; *p != '\0'; ++p) {
        if (*p == '"' || *p == '\\') {
            len += 2;
        } else if (*p < 0x20) {
            len += sizeof("\\u00ff") - 1;
        } else {
            ++len;
        }
    }
    return len;
}


static int addJsonEscapedBuf(es_str_t **const buf, const uchar *const str) {
    static const char hex[] = "0123456789abcdef";
    const uchar *chunk = str;
    int r = 0;

    if (str == NULL) return 0;

    const uchar *p;
    for (p = str; *p != '\0'; ++p) {
        char esc[sizeof("\\u00ff") - 1];
        size_t escLen;

        if (*p == '"' || *p == '\\') {
            esc[0] = '\\';
            esc[1] = (char)*p;
            escLen = 2;
        } else if (*p < 0x20) {
            esc[0] = '\\';
            esc[1] = 'u';
            esc[2] = '0';
            esc[3] = '0';
            esc[4] = hex[*p >> 4];
            esc[5] = hex[*p & 0x0f];
            escLen = sizeof("\\u00ff") - 1;
        } else {
            continue;
        }

        if (p > chunk) r = es_addBuf(buf, (const char *)chunk, (size_t)(p - chunk));
        if (r == 0) r = es_addBuf(buf, esc, escLen);
        if (r != 0) return r;
        chunk = p + 1;
    }

    if (p > chunk) r = es_addBuf(buf, (const char *)chunk, (size_t)(p - chunk));
    return r;
}


static rsRetVal ATTR_NONNULL(1) validateActionStrings(const instanceData *const pData, uchar **const tpls) {
    DEFiRet;

    if (tpls == NULL) {
        LogError(0, RS_RET_INVALID_PARAMS,
                 "omelasticsearch: action template strings are missing - "
                 "cannot submit message");
        ABORT_FINALIZE(RS_RET_INVALID_PARAMS);
    }

    for (int i = 0; i < pData->iNumTpls; ++i) {
        if (tpls[i] == NULL) {
            LogError(0, RS_RET_INVALID_PARAMS,
                     "omelasticsearch: rendered action template string %d is "
                     "NULL - cannot submit message",
                     i);
            ABORT_FINALIZE(RS_RET_INVALID_PARAMS);
        }
    }

finalize_it:
    RETiRet;
}


/* Percent-encode a dynamic template value for use in the non-bulk
 * request URL. Message-derived values must stay inside the single
 * URL segment or query value the operator assigned them to, so every
 * byte outside the RFC 3986 unreserved set is encoded.
 */
static int addUrlEncodedBuf(es_str_t **const buf, const uchar *const str) {
    static const char hex[] = "0123456789ABCDEF";
    const uchar *chunk = str;
    int r = 0;

    if (str == NULL) return 0;

    const uchar *p;
    for (p = str; *p != 0; ++p) {
        if ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '-' ||
            *p == '.' || *p == '_' || *p == '~') {
            continue;
        }
        char esc[3];
        esc[0] = '%';
        esc[1] = hex[*p >> 4];
        esc[2] = hex[*p & 0x0f];
        if (p > chunk) r = es_addBuf(buf, (const char *)chunk, (size_t)(p - chunk));
        if (r == 0) r = es_addBuf(buf, esc, sizeof(esc));
        if (r != 0) return r;
        chunk = p + 1;
    }
    if (p > chunk) r = es_addBuf(buf, (const char *)chunk, (size_t)(p - chunk));
    return r;
}


/* Append a search index, search type, parent or pipeline value to the
 * non-bulk request URL. A dynamic (template-rendered) value is
 * percent-encoded, so message-derived text stays inside the single
 * URL segment or query value the operator assigned it to. A static
 * configuration value is appended unchanged: an operator may
 * deliberately configure a pre-encoded value (for example an
 * Elasticsearch date math index name such as "%3Clogs-...%3E"), and
 * encoding it again would corrupt it.
 */
static int addUrlValueBuf(es_str_t **const buf, const uchar *const str, const sbool dyn) {
    if (dyn) return addUrlEncodedBuf(buf, str);
    if (str == NULL) return 0;
    return es_addBuf(buf, (const char *)str, ustrlen(str));
}


/* A dynamic path segment that renders to exactly "." or ".." cannot
 * be made safe by percent-encoding: dots belong to the unreserved set,
 * and curl normalizes dot segments in the request path (and may treat
 * "%2e" as a dot), which would silently retarget the request to a
 * different endpoint. Such a value is rejected instead. The rejection
 * is a failure of that single message (RS_RET_DATAFAIL): curlPost()
 * handles it like checkResult() handles a data failure, so it never
 * latches the action worker into the data-fail state and later
 * messages are still processed.
 */
static sbool isDotSegment(const uchar *const str) {
    return str != NULL && (!ustrcmp(str, (const uchar *)".") || !ustrcmp(str, (const uchar *)".."));
}


static rsRetVal ATTR_NONNULL(1) setPostURL(wrkrInstanceData_t *const pWrkrData, uchar **const tpls) {
    uchar *searchIndex = NULL;
    uchar *searchType = NULL;
    uchar *actualSearchType = (uchar *)"_doc";
    uchar *pipelineName;
    uchar *parent;
    uchar *bulkId;
    char *baseUrl;
    es_str_t *url;
    int r = 0;
    DEFiRet;
    instanceData *const pData = pWrkrData->pData;
    char separator;
    const int bulkmode = pData->bulkmode;

    baseUrl = (char *)pData->serverBaseUrls[pWrkrData->serverIndex];
    url = es_newStrFromCStr(baseUrl, strlen(baseUrl));
    if (url == NULL) {
        LogError(0, RS_RET_OUT_OF_MEMORY, "omelasticsearch: error allocating new estr for POST url.");
        ABORT_FINALIZE(RS_RET_ERR);
    }

    separator = '?';

    if (bulkmode) {
        r = es_addBuf(&url, "_bulk", sizeof("_bulk") - 1);
        parent = NULL;
    } else {
        getIndexTypeAndParent(pData, tpls, &searchIndex, &searchType, &parent, &bulkId, &pipelineName);
        if (searchIndex != NULL) {
            if (pData->dynSrchIdx && isDotSegment(searchIndex)) {
                LogError(0, RS_RET_DATAFAIL,
                         "omelasticsearch: dynamic search index renders to '.' or '..' - "
                         "refusing to build the request URL");
                /* The rejected message has no URL of its own: clear the
                 * last-used URL, so its error record does not carry the
                 * previous message's URL.
                 */
                free(pWrkrData->restURL);
                pWrkrData->restURL = NULL;
                ABORT_FINALIZE(RS_RET_DATAFAIL);
            }
            r = addUrlValueBuf(&url, searchIndex, pData->dynSrchIdx);
            if (searchType != NULL && searchType[0] != '\0') {
                actualSearchType = searchType;
                if (pData->dynSrchType && isDotSegment(searchType)) {
                    LogError(0, RS_RET_DATAFAIL,
                             "omelasticsearch: dynamic search type renders to '.' or '..' - "
                             "refusing to build the request URL");
                    free(pWrkrData->restURL);
                    pWrkrData->restURL = NULL;
                    ABORT_FINALIZE(RS_RET_DATAFAIL);
                }
            }
            if (r == 0) r = es_addChar(&url, '/');
            if (r == 0) r = addUrlValueBuf(&url, actualSearchType, pData->dynSrchType);
        }
        if (pipelineName != NULL && (!pData->skipPipelineIfEmpty || pipelineName[0] != '\0')) {
            if (r == 0) r = es_addChar(&url, separator);
            if (r == 0) r = es_addBuf(&url, "pipeline=", sizeof("pipeline=") - 1);
            if (r == 0) r = addUrlValueBuf(&url, pipelineName, pData->dynPipelineName);
            separator = '&';
        }
    }

    if (pData->timeout != NULL) {
        if (r == 0) r = es_addChar(&url, separator);
        if (r == 0) r = es_addBuf(&url, "timeout=", sizeof("timeout=") - 1);
        if (r == 0) r = es_addBuf(&url, (char *)pData->timeout, ustrlen(pData->timeout));
        separator = '&';
    }

    if (parent != NULL) {
        if (r == 0) r = es_addChar(&url, separator);
        if (r == 0) r = es_addBuf(&url, "parent=", sizeof("parent=") - 1);
        if (r == 0) r = addUrlValueBuf(&url, parent, pData->dynParent);
    }

    if (r != 0) {
        LogError(0, RS_RET_OUT_OF_MEMORY, "omelasticsearch: error building POST url.");
        ABORT_FINALIZE(RS_RET_SUSPENDED);
    }

    if (pWrkrData->restURL != NULL) free(pWrkrData->restURL);

    pWrkrData->restURL = (uchar *)es_str2cstr(url, NULL);
    curl_easy_setopt(pWrkrData->curlPostHandle, CURLOPT_URL, pWrkrData->restURL);
    DBGPRINTF("omelasticsearch: using REST URL: '%s'\n", pWrkrData->restURL);

finalize_it:
    if (url != NULL) es_deleteStr(url);
    RETiRet;
}


/* this method computes the expected size of adding the next message into
 * the batched request to elasticsearch
 */
static size_t computeMessageSize(const wrkrInstanceData_t *const pWrkrData,
                                 const uchar *const message,
                                 uchar **const tpls) {
    size_t r = sizeof(META_END) - 1 + sizeof("\n") - 1;
    if (pWrkrData->pData->writeOperation == ES_WRITE_CREATE)
        r += sizeof(META_STRT_CREATE) - 1;
    else
        r += sizeof(META_STRT) - 1;

    uchar *searchIndex = NULL;
    uchar *searchType;
    uchar *parent = NULL;
    uchar *bulkId = NULL;
    uchar *pipelineName;

    getIndexTypeAndParent(pWrkrData->pData, tpls, &searchIndex, &searchType, &parent, &bulkId, &pipelineName);
    r += ustrlen((char *)message);
    if (searchIndex != NULL) {
        if (pWrkrData->pData->writeOperation == ES_WRITE_CREATE) r += sizeof(META_IX) - 1;
        r += jsonEscapedLen(searchIndex);
        if (searchType != NULL && searchType[0] != '\0') {
            r += sizeof(META_TYPE) - 1 + jsonEscapedLen(searchType);
        }
    }
    if (parent != NULL) {
        r += sizeof(META_PARENT) - 1 + jsonEscapedLen(parent);
    }
    if (bulkId != NULL) {
        r += sizeof(META_ID) - 1 + jsonEscapedLen(bulkId);
    }
    if (pipelineName != NULL && (!pWrkrData->pData->skipPipelineIfEmpty || pipelineName[0] != '\0')) {
        r += sizeof(META_PIPELINE) - 1 + jsonEscapedLen(pipelineName);
    }

    return r;
}


/* this method does not directly submit but builds a batch instead. It
 * may submit, if we have dynamic index/type and the current type or
 * index changes.
 */
static rsRetVal buildBatch(wrkrInstanceData_t *pWrkrData, uchar *message, uchar **tpls) {
    int length = strlen((char *)message);
    int r;
    int endQuote = 1;
    uchar *searchIndex = NULL;
    uchar *searchType;
    uchar *parent = NULL;
    uchar *bulkId = NULL;
    uchar *pipelineName;
    DEFiRet;

    getIndexTypeAndParent(pWrkrData->pData, tpls, &searchIndex, &searchType, &parent, &bulkId, &pipelineName);
    if (pWrkrData->pData->writeOperation == ES_WRITE_CREATE) {
        r = es_addBuf(&pWrkrData->batch.data, META_STRT_CREATE, sizeof(META_STRT_CREATE) - 1);
        endQuote = 0;
    } else
        r = es_addBuf(&pWrkrData->batch.data, META_STRT, sizeof(META_STRT) - 1);
    if (searchIndex != NULL) {
        endQuote = 1;
        if (pWrkrData->pData->writeOperation == ES_WRITE_CREATE)
            if (r == 0) r = es_addBuf(&pWrkrData->batch.data, META_IX, sizeof(META_IX) - 1);
        if (r == 0) r = addJsonEscapedBuf(&pWrkrData->batch.data, searchIndex);
        if (searchType != NULL && searchType[0] != '\0') {
            if (r == 0) r = es_addBuf(&pWrkrData->batch.data, META_TYPE, sizeof(META_TYPE) - 1);
            if (r == 0) r = addJsonEscapedBuf(&pWrkrData->batch.data, searchType);
        }
    }
    if (parent != NULL) {
        endQuote = 1;
        if (r == 0) r = es_addBuf(&pWrkrData->batch.data, META_PARENT, sizeof(META_PARENT) - 1);
        if (r == 0) r = addJsonEscapedBuf(&pWrkrData->batch.data, parent);
    }
    if (pipelineName != NULL && (!pWrkrData->pData->skipPipelineIfEmpty || pipelineName[0] != '\0')) {
        endQuote = 1;
        if (r == 0) r = es_addBuf(&pWrkrData->batch.data, META_PIPELINE, sizeof(META_PIPELINE) - 1);
        if (r == 0) r = addJsonEscapedBuf(&pWrkrData->batch.data, pipelineName);
    }
    if (bulkId != NULL) {
        endQuote = 1;
        if (r == 0) r = es_addBuf(&pWrkrData->batch.data, META_ID, sizeof(META_ID) - 1);
        if (r == 0) r = addJsonEscapedBuf(&pWrkrData->batch.data, bulkId);
    }
    if (endQuote == 0) {
        if (r == 0) r = es_addBuf(&pWrkrData->batch.data, META_END_NOQUOTE, sizeof(META_END_NOQUOTE) - 1);
    } else {
        if (r == 0) r = es_addBuf(&pWrkrData->batch.data, META_END, sizeof(META_END) - 1);
    }
    if (r == 0) r = es_addBuf(&pWrkrData->batch.data, (char *)message, length);
    if (r == 0) r = es_addBuf(&pWrkrData->batch.data, "\n", sizeof("\n") - 1);
    if (r != 0) {
        LogError(0, RS_RET_ERR, "omelasticsearch: growing batch failed with code %d", r);
        ABORT_FINALIZE(RS_RET_ERR);
    }
    ++pWrkrData->batch.nmemb;
    iRet = RS_RET_OK;

finalize_it:
    RETiRet;
}

/* The URL of the request an error record reports on. A message can be
 * rejected before any request was built (and before the worker's first
 * submission), in which case no URL stands yet and the record carries
 * an empty one; fjson_object_new_string() must never see the NULL.
 */
static const char *errorRecordUrl(const wrkrInstanceData_t *const pWrkrData) {
    return pWrkrData->restURL == NULL ? "" : (const char *)pWrkrData->restURL;
}

/*
 * Dumps entire bulk request and response in error log
 */
static rsRetVal getDataErrorDefault(wrkrInstanceData_t *pWrkrData,
                                    fjson_object **pReplyRoot,
                                    uchar *reqmsg,
                                    char **rendered) {
    DEFiRet;
    fjson_object *req = NULL;
    fjson_object *errRoot = NULL;
    fjson_object *replyRoot = *pReplyRoot;

    if ((req = fjson_object_new_object()) == NULL) ABORT_FINALIZE(RS_RET_ERR);
    fjson_object_object_add(req, "url", fjson_object_new_string(errorRecordUrl(pWrkrData)));
    fjson_object_object_add(req, "postdata", fjson_object_new_string((char *)reqmsg));

    if ((errRoot = fjson_object_new_object()) == NULL) ABORT_FINALIZE(RS_RET_ERR);
    fjson_object_object_add(errRoot, "request", req);
    fjson_object_object_add(errRoot, "reply", replyRoot);
    *rendered = strdup((char *)fjson_object_to_json_string(errRoot));

    req = NULL;
    fjson_object_put(errRoot);

    *pReplyRoot = NULL; /* tell caller not to delete once again! */

finalize_it:
    fjson_object_put(req);
    RETiRet;
}

/*
 * Sets bulkRequestNextSectionStart pointer to next sections start in the buffer pointed by bulkRequest.
 * Sections are marked by { and }
 */
static rsRetVal getSection(const char *bulkRequest, const char **bulkRequestNextSectionStart) {
    DEFiRet;
    const char *idx = 0;
    if ((idx = strchr(bulkRequest, '\n')) != 0) /*intermediate section*/
    {
        *bulkRequestNextSectionStart = ++idx;
    } else {
        *bulkRequestNextSectionStart = 0;
        ABORT_FINALIZE(RS_RET_ERR);
    }

finalize_it:
    RETiRet;
}

/*
 * Sets the new string in singleRequest for one request in bulkRequest
 * and sets lastLocation pointer to the location till which bulkrequest has been parsed.
 * (used as input to make function thread safe.)
 */
static rsRetVal getSingleRequest(const char *bulkRequest, char **singleRequest, const char **lastLocation) {
    DEFiRet;
    const char *req = bulkRequest;
    const char *start = bulkRequest;
    if (getSection(req, &req) != RS_RET_OK) ABORT_FINALIZE(RS_RET_ERR);

    if (getSection(req, &req) != RS_RET_OK) ABORT_FINALIZE(RS_RET_ERR);

    CHKmalloc(*singleRequest = (char *)calloc(req - start + 1 + 1, 1));
    /* (req - start+ 1 == length of data + 1 for terminal char)*/
    memcpy(*singleRequest, start, req - start);
    *lastLocation = req;

finalize_it:
    RETiRet;
}

/*
 * check the status of response from ES
 */
static int checkReplyStatus(fjson_object *ok) {
    return (ok == NULL || !fjson_object_is_type(ok, fjson_type_int) || fjson_object_get_int(ok) < 0 ||
            fjson_object_get_int(ok) > 299);
}

static int ATTR_NONNULL(1) isRetryableBulkStatus(fjson_object *response_body, const int status) {
    fjson_object *error = NULL;
    fjson_object *errtype = NULL;
    const char *type = NULL;

    if (status == 429 || status >= 500) return 1;

    if (status != 403) return 0;

    if (fjson_object_object_get_ex(response_body, "error", &error) &&
        fjson_object_object_get_ex(error, "type", &errtype)) {
        type = fjson_object_get_string(errtype);
    }

    return type != NULL && strcmp(type, "cluster_block_exception") == 0;
}

/*
 * Context object for error file content creation or status check
 * response_item - the full {"create":{"_index":"idxname",.....}}
 * response_body - the inner hash of the response_item - {"_index":"idxname",...}
 * status - the "status" field from the inner hash - "status":500
 *          should be able to use fjson_object_get_int(status) to get the http result code
 */
typedef struct exeContext {
    int statusCheckOnly;
    fjson_object *errRoot;
    rsRetVal (*prepareErrorFileContent)(struct exeContext *ctx,
                                        int itemStatus,
                                        char *request,
                                        char *response,
                                        fjson_object *response_item,
                                        fjson_object *response_body,
                                        fjson_object *status);
    es_write_ops_t writeOperation;
    ratelimit_t *ratelimiter;
    ruleset_t *retryRuleset;
    struct json_tokener *jTokener;
    wrkrInstanceData_t *pWrkrData; /* set for the retryfailures context only */
} context;

static rsRetVal ATTR_NONNULL() writeDataError(wrkrInstanceData_t *const pWrkrData,
                                              instanceData *const pData,
                                              fjson_object **const pReplyRoot,
                                              uchar *const reqmsg);

/*
 * get content to be written in error file using context passed
 */
static rsRetVal parseRequestAndResponseForContext(wrkrInstanceData_t *pWrkrData,
                                                  fjson_object **pReplyRoot,
                                                  uchar *reqmsg,
                                                  context *ctx) {
    DEFiRet;
    fjson_object *replyRoot = *pReplyRoot;
    int i;
    int numitems;
    fjson_object *items = NULL, *jo_errors = NULL;
    int sawRetriableError = 0;
    int sawPermanentError = 0;
    int sawSuccess = 0;

    /*iterate over items*/
    if (!fjson_object_object_get_ex(replyRoot, "items", &items)) {
        LogError(0, RS_RET_DATAFAIL,
                 "omelasticsearch: error in elasticsearch reply: "
                 "bulkmode insert does not return array, reply is: %s",
                 pWrkrData->reply);
        ABORT_FINALIZE(RS_RET_DATAFAIL);
    }

    numitems = fjson_object_array_length(items);

    int errors = 0;
    const int has_errors = fjson_object_object_get_ex(replyRoot, "errors", &jo_errors);
    const int errors_is_boolean = has_errors && fjson_object_is_type(jo_errors, fjson_type_boolean);
    if (errors_is_boolean) {
        errors = fjson_object_get_boolean(jo_errors);
        if (!errors && pWrkrData->pData->retryFailures) {
            STATSCOUNTER_ADD(indexSuccess, mutIndexSuccess, numitems);
            return RS_RET_OK;
        }
    }

    /* Both Elasticsearch and OpenSearch set errors to false only when every
     * item in a bulk response succeeded. Without retry or error-file handling,
     * there is no per-item work left to do. Keep the full parsing path for
     * absent or failing errors fields so malformed responses stay conservative.
     */
    if (errors_is_boolean && !errors && !pWrkrData->pData->retryFailures && pWrkrData->pData->errorFile == NULL) {
        return RS_RET_OK;
    }

    if (reqmsg) {
        DBGPRINTF("omelasticsearch: Entire request %s\n", reqmsg);
    } else {
        DBGPRINTF("omelasticsearch: Empty request\n");
    }
    const char *lastReqRead = (char *)reqmsg;

    DBGPRINTF("omelasticsearch: %d items in reply\n", numitems);
    for (i = 0; i < numitems; ++i) {
        fjson_object *item = NULL;
        fjson_object *result = NULL;
        fjson_object *ok = NULL;
        int itemStatus = 0;
        item = fjson_object_array_get_idx(items, i);
        if (item == NULL) {
            LogError(0, RS_RET_DATAFAIL,
                     "omelasticsearch: error in elasticsearch reply: "
                     "cannot obtain reply array item %d",
                     i);
            ABORT_FINALIZE(RS_RET_DATAFAIL);
        }
        fjson_object_object_get_ex(item, "create", &result);
        if (result == NULL || !fjson_object_is_type(result, fjson_type_object)) {
            fjson_object_object_get_ex(item, "index", &result);
            if (result == NULL || !fjson_object_is_type(result, fjson_type_object)) {
                LogError(0, RS_RET_DATAFAIL,
                         "omelasticsearch: error in elasticsearch reply: "
                         "cannot obtain 'result' item for #%d",
                         i);
                ABORT_FINALIZE(RS_RET_DATAFAIL);
            }
        }

        fjson_object_object_get_ex(result, "status", &ok);
        itemStatus = checkReplyStatus(ok);
        const int status = (ok != NULL && fjson_object_is_type(ok, fjson_type_int)) ? fjson_object_get_int(ok) : 0;
        if (ctx->statusCheckOnly) {
            if (itemStatus) {
                if (isRetryableBulkStatus(result, status)) {
                    sawRetriableError = 1;
                } else {
                    sawPermanentError = 1;
                }
            } else {
                sawSuccess = 1;
            }
        }

        char *request = 0;
        char *response = 0;
        if (ctx->statusCheckOnly || (NULL == lastReqRead)) {
            if (itemStatus) {
                DBGPRINTF(
                    "omelasticsearch: error in elasticsearch reply: item %d, "
                    "status is %d\n",
                    i, status);
                if (!ctx->statusCheckOnly) {
                    DBGPRINTF("omelasticsearch: status check found error.\n");
                    ABORT_FINALIZE(RS_RET_DATAFAIL);
                }
            }

        } else {
            if (getSingleRequest(lastReqRead, &request, &lastReqRead) != RS_RET_OK) {
                DBGPRINTF("omelasticsearch: Couldn't get post request\n");
                ABORT_FINALIZE(RS_RET_ERR);
            }
            response = (char *)fjson_object_to_json_string_ext(result, FJSON_TO_STRING_PLAIN);

            if (response == NULL) {
                free(request); /*as its has been assigned.*/
                DBGPRINTF(
                    "omelasticsearch: Error getting fjson_object_to_string_ext. Cannot "
                    "continue\n");
                ABORT_FINALIZE(RS_RET_ERR);
            }

            /*call the context*/
            rsRetVal ret = ctx->prepareErrorFileContent(ctx, itemStatus, request, response, item, result, ok);

            /*free memory in any case*/
            free(request);

            if (ret != RS_RET_OK) {
                DBGPRINTF("omelasticsearch: Error in preparing errorfileContent. Cannot continue\n");
                ABORT_FINALIZE(RS_RET_ERR);
            }
        }
    }
    if (ctx->statusCheckOnly && sawRetriableError) {
        if (!sawPermanentError && !sawSuccess) {
            LogError(0, RS_RET_SUSPENDED,
                     "omelasticsearch: suspending action because bulk response contains only retryable item errors");
            ABORT_FINALIZE(RS_RET_SUSPENDED);
        }
        DBGPRINTF(
            "omelasticsearch: retryable bulk item errors are mixed with "
            "successful or permanent responses; preserving per-item data-failure handling\n");
        ABORT_FINALIZE(RS_RET_DATAFAIL);
    }
    if (ctx->statusCheckOnly && sawPermanentError) ABORT_FINALIZE(RS_RET_DATAFAIL);

finalize_it:
    RETiRet;
}

/*
 * Dumps only failed requests of bulk insert
 */
static rsRetVal getDataErrorOnly(context *ctx,
                                 int itemStatus,
                                 char *request,
                                 char *response,
                                 fjson_object *response_item,
                                 fjson_object *response_body,
                                 fjson_object *status) {
    DEFiRet;
    (void)response_item; /* unused */
    (void)response_body; /* unused */
    (void)status; /* unused */
    if (itemStatus) {
        fjson_object *onlyErrorResponses = NULL;
        fjson_object *onlyErrorRequests = NULL;

        if (!fjson_object_object_get_ex(ctx->errRoot, "reply", &onlyErrorResponses)) {
            DBGPRINTF(
                "omelasticsearch: Failed to get reply json array. Invalid context. Cannot "
                "continue\n");
            ABORT_FINALIZE(RS_RET_ERR);
        }
        fjson_object_array_add(onlyErrorResponses, fjson_object_new_string(response));

        if (!fjson_object_object_get_ex(ctx->errRoot, "request", &onlyErrorRequests)) {
            DBGPRINTF(
                "omelasticsearch: Failed to get request json array. Invalid context. Cannot "
                "continue\n");
            ABORT_FINALIZE(RS_RET_ERR);
        }

        fjson_object_array_add(onlyErrorRequests, fjson_object_new_string(request));
    }

finalize_it:
    RETiRet;
}

/*
 * Dumps all requests of bulk insert interleaved with request and response
 */

static rsRetVal getDataInterleaved(context *ctx,
                                   int __attribute__((unused)) itemStatus,
                                   char *request,
                                   char *response,
                                   fjson_object *response_item,
                                   fjson_object *response_body,
                                   fjson_object *status) {
    DEFiRet;
    (void)response_item; /* unused */
    (void)response_body; /* unused */
    (void)status; /* unused */
    fjson_object *interleaved = NULL;
    if (!fjson_object_object_get_ex(ctx->errRoot, "response", &interleaved)) {
        DBGPRINTF("omelasticsearch: Failed to get response json array. Invalid context. Cannot continue\n");
        ABORT_FINALIZE(RS_RET_ERR);
    }

    fjson_object *interleavedNode = NULL;
    /*create interleaved node that has req and response json data*/
    if ((interleavedNode = fjson_object_new_object()) == NULL) {
        DBGPRINTF("omelasticsearch: Failed to create interleaved node. Cann't continue\n");
        ABORT_FINALIZE(RS_RET_ERR);
    }
    fjson_object_object_add(interleavedNode, "request", fjson_object_new_string(request));
    fjson_object_object_add(interleavedNode, "reply", fjson_object_new_string(response));

    fjson_object_array_add(interleaved, interleavedNode);


finalize_it:
    RETiRet;
}


/*
 * Dumps only failed requests of bulk insert interleaved with request and response
 */

static rsRetVal getDataErrorOnlyInterleaved(context *ctx,
                                            int itemStatus,
                                            char *request,
                                            char *response,
                                            fjson_object *response_item,
                                            fjson_object *response_body,
                                            fjson_object *status) {
    DEFiRet;
    if (itemStatus) {
        if (getDataInterleaved(ctx, itemStatus, request, response, response_item, response_body, status) != RS_RET_OK) {
            ABORT_FINALIZE(RS_RET_ERR);
        }
    }

finalize_it:
    RETiRet;
}

/* input JSON looks like this:
 * {"someoperation":{"field1":"value1","field2":{.....}}}
 * output looks like this:
 * {"writeoperation":"someoperation","field1":"value1","field2":{.....}}
 */
static rsRetVal formatBulkReqOrResp(fjson_object *jo_input, fjson_object *jo_output) {
    DEFiRet;
    fjson_object *jo = NULL;
    struct json_object_iterator it = json_object_iter_begin(jo_input);
    struct json_object_iterator itEnd = json_object_iter_end(jo_input);

    /* set the writeoperation if not already set */
    if (!fjson_object_object_get_ex(jo_output, "writeoperation", NULL)) {
        const char *optype = NULL;
        if (!json_object_iter_equal(&it, &itEnd)) optype = json_object_iter_peek_name(&it);
        if (optype) {
            jo = json_object_new_string(optype);
        } else {
            jo = json_object_new_string("unknown");
        }
        CHKmalloc(jo);
        json_object_object_add(jo_output, "writeoperation", jo);
    }
    if (!json_object_iter_equal(&it, &itEnd)) {
        /* now iterate the operation object */
        jo = json_object_iter_peek_value(&it);
        it = json_object_iter_begin(jo);
        itEnd = json_object_iter_end(jo);
        while (!json_object_iter_equal(&it, &itEnd)) {
            const char *name = json_object_iter_peek_name(&it);
            /* do not overwrite existing fields */
            if (!fjson_object_object_get_ex(jo_output, name, NULL)) {
                json_object_object_add(jo_output, name, json_object_get(json_object_iter_peek_value(&it)));
            }
            json_object_iter_next(&it);
        }
    }
finalize_it:
    RETiRet;
}

/* request string looks like this (other fields are "_parent" and "pipeline")
 * "{\"create\":{\"_index\": \"rsyslog_testbench\",\"_type\":\"test-type\",
 *   \"_id\":\"FAEAFC0D17C847DA8BD6F47BC5B3800A\"}}\n
 * {\"msgnum\":\"x00000000\",\"viaq_msg_id\":\"FAEAFC0D17C847DA8BD6F47BC5B3800A\"}\n"
 * store the metadata header fields in the metadata object
 * start = first \n + 1
 * end = last \n
 *
 * The error messages do not quote the request. They may be routed to this same
 * action. If its template does not escape them, a quoted request would make the
 * next request invalid as well, and so on without end.
 */
static rsRetVal createMsgFromRequest(const char *request, context *ctx, smsg_t **msg, fjson_object *omes) {
    DEFiRet;
    fjson_object *jo_msg = NULL, *jo_metadata = NULL, *jo_request = NULL;
    const char *datastart, *dataend;
    size_t datalen;
    enum json_tokener_error json_error;

    *msg = NULL;
    if (!(datastart = strchr(request, '\n')) || (datastart[1] != '{')) {
        LogError(0, RS_RET_ERR,
                 "omelasticsearch: malformed original request - "
                 "could not find start of original data");
        ABORT_FINALIZE(RS_RET_ERR);
    }
    datalen = datastart - request;
    json_tokener_reset(ctx->jTokener);
    jo_metadata = json_tokener_parse_ex(ctx->jTokener, request, datalen);
    json_error = fjson_tokener_get_error(ctx->jTokener);
    if (!jo_metadata || (json_error != fjson_tokener_success)) {
        LogError(0, RS_RET_ERR,
                 "omelasticsearch: parse error [%s] - could not convert original "
                 "request metadata header JSON back into JSON object",
                 fjson_tokener_error_desc(json_error));
        ABORT_FINALIZE(RS_RET_ERR);
    }
    CHKiRet(formatBulkReqOrResp(jo_metadata, omes));

    datastart++; /* advance to '{' */
    if (!(dataend = strchr(datastart, '\n')) || (dataend[1] != '\0')) {
        LogError(0, RS_RET_ERR,
                 "omelasticsearch: malformed original request - "
                 "could not find end of original data");
        ABORT_FINALIZE(RS_RET_ERR);
    }
    datalen = dataend - datastart;
    json_tokener_reset(ctx->jTokener);
    jo_request = json_tokener_parse_ex(ctx->jTokener, datastart, datalen);
    json_error = fjson_tokener_get_error(ctx->jTokener);
    if (!jo_request || (json_error != fjson_tokener_success)) {
        LogError(0, RS_RET_ERR,
                 "omelasticsearch: parse error [%s] - could not convert original "
                 "request JSON back into JSON object",
                 fjson_tokener_error_desc(json_error));
        ABORT_FINALIZE(RS_RET_ERR);
    }

    CHKiRet(msgConstruct(msg));
    MsgSetFlowControlType(*msg, eFLOWCTL_FULL_DELAY);
    MsgSetInputName(*msg, pInputName);
    if (fjson_object_object_get_ex(jo_request, "message", &jo_msg)) {
        const char *rawmsg = json_object_get_string(jo_msg);
        const size_t msgLen = (size_t)json_object_get_string_len(jo_msg);
        MsgSetRawMsg(*msg, rawmsg, msgLen);
    } else {
        /* use entire data part of request as rawmsg */
        MsgSetRawMsg(*msg, datastart, datalen);
    }
    MsgSetMSGoffs(*msg, 0); /* we do not have a header... */
    MsgSetTAG(*msg, (const uchar *)"omes", 4);
    /* msgAddJSON() takes over the object, also when it fails */
    fjson_object *const jo_data = jo_request;
    jo_request = NULL;
    CHKiRet(msgAddJSON(*msg, (uchar *)"!", jo_data, 0, 0));

finalize_it:
    if (jo_metadata) json_object_put(jo_metadata);
    if (jo_request) json_object_put(jo_request);
    RETiRet;
}


/* Write one item of a bulk request to the error file. The record has the same
 * structure as one for a complete bulk request, with a single item.
 */
static rsRetVal ATTR_NONNULL()
    writeItemError(wrkrInstanceData_t *const pWrkrData, char *const request, fjson_object *const response_item) {
    fjson_object *root = NULL;
    fjson_object *items = NULL;
    DEFiRet;

    CHKmalloc(root = fjson_object_new_object());
    CHKmalloc(items = fjson_object_new_array());
    fjson_object_object_add(root, "errors", fjson_object_new_boolean(1));
    fjson_object_array_add(items, fjson_object_get(response_item));
    fjson_object_object_add(root, "items", items);
    items = NULL;
    CHKiRet(writeDataError(pWrkrData, pWrkrData->pData, &root, (uchar *)request));

finalize_it:
    fjson_object_put(items);
    fjson_object_put(root);
    RETiRet;
}

static rsRetVal getDataRetryFailures(context *ctx,
                                     int itemStatus,
                                     char *request,
                                     char *response,
                                     fjson_object *response_item,
                                     fjson_object *response_body,
                                     fjson_object *status) {
    DEFiRet;
    fjson_object *omes = NULL, *jo = NULL;
    int istatus = fjson_object_get_int(status);
    int iscreateop = 0;
    const char *optype = NULL;
    smsg_t *msg = NULL;
    int need_free_omes = 0;

    (void)response;
    (void)response_body;
    CHKmalloc(omes = json_object_new_object());
    need_free_omes = 1;
    /* this adds metadata header fields to omes */
    if (RS_RET_OK != (iRet = createMsgFromRequest(request, ctx, &msg, omes))) {
        if (msg != NULL) msgDestruct(&msg);
        if (iRet == RS_RET_OUT_OF_MEMORY) FINALIZE;
        /* Only this item cannot be turned back into a message. It must not
         * keep the other items of the batch from being retried. */
        STATSCOUNTER_INC(indexBadResponse, mutIndexBadResponse);
        DBGPRINTF("omelasticsearch: item not retried, request: %s\n", request);
        if (itemStatus) writeItemError(ctx->pWrkrData, request, response_item);
        ABORT_FINALIZE(RS_RET_OK);
    }
    /* this adds response fields as local variables to omes */
    if (RS_RET_OK != (iRet = formatBulkReqOrResp(response_item, omes))) {
        if (iRet != RS_RET_OUT_OF_MEMORY) {
            STATSCOUNTER_INC(indexBadResponse, mutIndexBadResponse);
        } else {
            ABORT_FINALIZE(iRet);
        }
    }
    if (fjson_object_object_get_ex(omes, "writeoperation", &jo)) {
        optype = json_object_get_string(jo);
        if (optype && !strcmp("create", optype)) iscreateop = 1;
        if (optype && !strcmp("index", optype) && (ctx->writeOperation == ES_WRITE_INDEX)) iscreateop = 1;
    }

    if (!optype) {
        STATSCOUNTER_INC(indexBadResponse, mutIndexBadResponse);
        LogMsg(0, RS_RET_ERR, LOG_INFO, "omelasticsearch: no recognized operation type in response [%s]", response);
    } else if ((istatus == 200) || (istatus == 201)) {
        STATSCOUNTER_INC(indexSuccess, mutIndexSuccess);
    } else if ((istatus == 409) && iscreateop) {
        STATSCOUNTER_INC(indexDuplicate, mutIndexDuplicate);
    } else if ((istatus == 400) || (istatus < 200)) {
        STATSCOUNTER_INC(indexBadArgument, mutIndexBadArgument);
    } else {
        fjson_object *error = NULL, *errtype = NULL;
        if (fjson_object_object_get_ex(omes, "error", &error) && fjson_object_object_get_ex(error, "type", &errtype)) {
            if (istatus == 429) {
                STATSCOUNTER_INC(indexBulkRejection, mutIndexBulkRejection);
            } else {
                STATSCOUNTER_INC(indexOtherResponse, mutIndexOtherResponse);
            }
        } else {
            STATSCOUNTER_INC(indexBadResponse, mutIndexBadResponse);
            LogMsg(0, RS_RET_ERR, LOG_INFO, "omelasticsearch: unexpected error response [%s]", response);
        }
    }

    need_free_omes = 0;
    CHKiRet(msgAddJSON(msg, (uchar *)".omes", omes, 0, 0));
    MsgSetRuleset(msg, ctx->retryRuleset);
    CHKiRet(ratelimitAddMsg(ctx->ratelimiter, NULL, msg));
finalize_it:
    if (need_free_omes) json_object_put(omes);
    RETiRet;
}

/*
 * get erroronly context
 */
static rsRetVal initializeErrorOnlyConext(wrkrInstanceData_t *pWrkrData, context *ctx) {
    DEFiRet;
    ctx->statusCheckOnly = 0;
    fjson_object *errRoot = NULL;
    fjson_object *onlyErrorResponses = NULL;
    fjson_object *onlyErrorRequests = NULL;
    if ((errRoot = fjson_object_new_object()) == NULL) ABORT_FINALIZE(RS_RET_ERR);

    if ((onlyErrorResponses = fjson_object_new_array()) == NULL) {
        fjson_object_put(errRoot);
        ABORT_FINALIZE(RS_RET_ERR);
    }
    if ((onlyErrorRequests = fjson_object_new_array()) == NULL) {
        fjson_object_put(errRoot);
        fjson_object_put(onlyErrorResponses);
        ABORT_FINALIZE(RS_RET_ERR);
    }

    fjson_object_object_add(errRoot, "url", fjson_object_new_string(errorRecordUrl(pWrkrData)));
    fjson_object_object_add(errRoot, "request", onlyErrorRequests);
    fjson_object_object_add(errRoot, "reply", onlyErrorResponses);
    ctx->errRoot = errRoot;
    ctx->prepareErrorFileContent = &getDataErrorOnly;
finalize_it:
    RETiRet;
}

/*
 * get interleaved context
 */
static rsRetVal initializeInterleavedConext(wrkrInstanceData_t *pWrkrData, context *ctx) {
    DEFiRet;
    ctx->statusCheckOnly = 0;
    fjson_object *errRoot = NULL;
    fjson_object *interleaved = NULL;
    if ((errRoot = fjson_object_new_object()) == NULL) ABORT_FINALIZE(RS_RET_ERR);
    if ((interleaved = fjson_object_new_array()) == NULL) {
        fjson_object_put(errRoot);
        ABORT_FINALIZE(RS_RET_ERR);
    }


    fjson_object_object_add(errRoot, "url", fjson_object_new_string(errorRecordUrl(pWrkrData)));
    fjson_object_object_add(errRoot, "response", interleaved);
    ctx->errRoot = errRoot;
    ctx->prepareErrorFileContent = &getDataInterleaved;
finalize_it:
    RETiRet;
}

/*get interleaved context*/
static rsRetVal initializeErrorInterleavedConext(wrkrInstanceData_t *pWrkrData, context *ctx) {
    DEFiRet;
    ctx->statusCheckOnly = 0;
    fjson_object *errRoot = NULL;
    fjson_object *interleaved = NULL;
    if ((errRoot = fjson_object_new_object()) == NULL) ABORT_FINALIZE(RS_RET_ERR);
    if ((interleaved = fjson_object_new_array()) == NULL) {
        fjson_object_put(errRoot);
        ABORT_FINALIZE(RS_RET_ERR);
    }


    fjson_object_object_add(errRoot, "url", fjson_object_new_string(errorRecordUrl(pWrkrData)));
    fjson_object_object_add(errRoot, "response", interleaved);
    ctx->errRoot = errRoot;
    ctx->prepareErrorFileContent = &getDataErrorOnlyInterleaved;
finalize_it:
    RETiRet;
}

/*get retry failures context*/
static rsRetVal initializeRetryFailuresContext(wrkrInstanceData_t *pWrkrData, context *ctx) {
    DEFiRet;
    ctx->statusCheckOnly = 0;
    fjson_object *errRoot = NULL;
    if ((errRoot = fjson_object_new_object()) == NULL) ABORT_FINALIZE(RS_RET_ERR);


    fjson_object_object_add(errRoot, "url", fjson_object_new_string(errorRecordUrl(pWrkrData)));
    ctx->errRoot = errRoot;
    ctx->prepareErrorFileContent = &getDataRetryFailures;
    ctx->pWrkrData = pWrkrData;
    CHKmalloc(ctx->jTokener = json_tokener_new());
finalize_it:
    RETiRet;
}


/* Close all files of the dynErrorFile cache. Caller must hold mutErrFile
 * or otherwise guarantee exclusive access (freeInstance).
 */
static void ATTR_NONNULL() closeDynErrFiles(instanceData *const pData) {
    if (pData->errFileCache == NULL) return;

    for (int i = 0; i < pData->dynErrorFileCacheSize; ++i) {
        errFileCacheEntry_t *const entry = &pData->errFileCache[i];
        if (entry->name == NULL) continue;
        close(entry->fd);
        free(entry->name);
        entry->name = NULL;
        entry->fd = -1;
    }
}


/* Copy a rendered error file name into buf for use in diagnostics. A
 * dynErrorFile name is built from message data, so control characters are
 * escaped as #ooo, like rsyslog does on receive, and the copy is truncated
 * to fit buf. lenBuf must be at least 1.
 */
#define ERRFILE_LOGNAME_LEN 512
static const char *ATTR_NONNULL() errFileNameForLog(const uchar *const name, char *const buf, const size_t lenBuf) {
    static const char octal[] = "01234567";
    size_t o = 0;

    for (const uchar *p = name; *p != '\0'; ++p) {
        if (*p < 0x20 || *p == 0x7f) {
            if (o + 4 >= lenBuf) break;
            buf[o++] = '#';
            buf[o++] = octal[(*p >> 6) & 07];
            buf[o++] = octal[(*p >> 3) & 07];
            buf[o++] = octal[*p & 07];
        } else {
            if (o + 1 >= lenBuf) break;
            buf[o++] = (char)*p;
        }
    }
    buf[o] = '\0';
    return buf;
}


/* Open an error file, creating missing parent directories like omfile does
 * with its createDirs default.
 */
static int ATTR_NONNULL() openErrFile(const uchar *const name) {
    const int flags = O_WRONLY | O_CREAT | O_APPEND | O_LARGEFILE | O_CLOEXEC;
    const mode_t mode = S_IRUSR | S_IWUSR | S_IRGRP | S_IWGRP;
    int fd;

    fd = open((const char *)name, flags, mode);
    if (fd == -1 && errno == ENOENT) {
        if (makeFileParentDirs(name, ustrlen(name), 0700, (uid_t)-1, (gid_t)-1, 0, 0) == 0) {
            fd = open((const char *)name, flags, mode);
        }
    }
    return fd;
}


/* Check a rendered dynErrorFile name. The name is built from message data,
 * so it must stay below the fixed leading directory of its template, using
 * the same lexical rules as omfile dynaFile. *ppChecked receives the
 * normalized name, which is the one to open.
 */
static rsRetVal ATTR_NONNULL()
    checkDynErrFileName(const instanceData *const pData, const uchar *const name, uchar **const ppChecked) {
    dynafilePathVerdict_t verdict;
    char logName[ERRFILE_LOGNAME_LEN];
    DEFiRet;

    if (name[0] == '\0') {
        LogError(0, RS_RET_ERR,
                 "omelasticsearch: dynErrorFile template '%s' rendered an empty file name "
                 "- error record discarded",
                 pData->errorFile);
        ABORT_FINALIZE(RS_RET_DISCARDMSG);
    }
    CHKiRet(dynafilePathCheck(name, pData->errFileBasePath, &verdict, ppChecked));
    if (verdict != DYNAFILE_PATH_OK) {
        LogError(0, RS_RET_ERR,
                 "omelasticsearch: dynErrorFile path traversal blocked: '%s' resolves outside "
                 "base '%s' - error record discarded",
                 errFileNameForLog(name, logName, sizeof(logName)),
                 pData->errFileBasePath == NULL ? (uchar *)"(none)" : pData->errFileBasePath);
        ABORT_FINALIZE(RS_RET_DISCARDMSG);
    }

finalize_it:
    RETiRet;
}


/* Return the descriptor for an error file. For a static errorFile, the
 * single descriptor is opened on first use. For dynErrorFile, a small LRU
 * cache of open files is kept, like omfile does for dynaFile. Caller must
 * hold mutErrFile.
 */
static rsRetVal ATTR_NONNULL() getErrFileFd(instanceData *const pData, const uchar *const name, int *const pFd) {
    errFileCacheEntry_t *entry = NULL;
    char logName[ERRFILE_LOGNAME_LEN];
    int fd;
    DEFiRet;

    if (!pData->dynErrorFile) {
        if (pData->fdErrFile == -1) {
            pData->fdErrFile = openErrFile(name);
            if (pData->fdErrFile == -1) {
                LogError(errno, RS_RET_ERR, "omelasticsearch: error opening error file %s",
                         errFileNameForLog(name, logName, sizeof(logName)));
                ABORT_FINALIZE(RS_RET_ERR);
            }
        }
        *pFd = pData->fdErrFile;
        FINALIZE;
    }

    /* dynamic case: find the file or the slot to (re)use */
    for (int i = 0; i < pData->dynErrorFileCacheSize; ++i) {
        errFileCacheEntry_t *const candidate = &pData->errFileCache[i];
        if (candidate->name != NULL && !ustrcmp(candidate->name, name)) {
            candidate->lastUsed = ++pData->errFileCacheClock;
            *pFd = candidate->fd;
            FINALIZE;
        }
        if (entry == NULL ||
            (entry->name != NULL && (candidate->name == NULL || candidate->lastUsed < entry->lastUsed))) {
            entry = candidate;
        }
    }

    if (entry == NULL) { /* cannot happen: cache size is at least 1 */
        ABORT_FINALIZE(RS_RET_ERR);
    }
    fd = openErrFile(name);
    if (fd == -1) {
        LogError(errno, RS_RET_ERR, "omelasticsearch: error opening error file %s",
                 errFileNameForLog(name, logName, sizeof(logName)));
        ABORT_FINALIZE(RS_RET_ERR);
    }
    if (entry->name != NULL) {
        DBGPRINTF("omelasticsearch: dynErrorFile cache full, closing '%s'\n",
                  errFileNameForLog(entry->name, logName, sizeof(logName)));
        close(entry->fd);
        free(entry->name);
        entry->name = NULL;
    }
    if ((entry->name = ustrdup(name)) == NULL) {
        close(fd);
        ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
    }
    entry->fd = fd;
    entry->lastUsed = ++pData->errFileCacheClock;
    *pFd = fd;

finalize_it:
    RETiRet;
}


/* write data error request/replies to separate error file
 * Note: we open the file but never close it before exit. If it
 * needs to be closed, HUP must be sent.
 */
static rsRetVal ATTR_NONNULL() writeDataError(wrkrInstanceData_t *const pWrkrData,
                                              instanceData *const pData,
                                              fjson_object **const pReplyRoot,
                                              uchar *const reqmsg) {
    char *rendered = NULL;
    size_t toWrite;
    ssize_t wrRet;
    int fdErrFile;
    char logName[ERRFILE_LOGNAME_LEN];
    sbool bMutLocked = 0;
    uchar *checkedName = NULL;
    const uchar *errFileName = pData->dynErrorFile ? pWrkrData->currErrFile : pData->errorFile;
    context ctx;
    ctx.errRoot = 0;
    ctx.writeOperation = pWrkrData->pData->writeOperation;
    ctx.ratelimiter = pWrkrData->pData->ratelimiter;
    ctx.retryRuleset = pWrkrData->pData->retryRuleset;
    ctx.jTokener = NULL;
    ctx.pWrkrData = NULL;
    DEFiRet;

    if (errFileName == NULL) {
        DBGPRINTF(
            "omelasticsearch: no local error logger defined - "
            "ignoring ES error information\n");
        FINALIZE;
    }
    if (pData->dynErrorFile) {
        CHKiRet(checkDynErrFileName(pData, errFileName, &checkedName));
        errFileName = checkedName;
    }

    pthread_mutex_lock(&pData->mutErrFile);
    bMutLocked = 1;

    DBGPRINTF("omelasticsearch: error file mode: erroronly='%d' errorInterleaved='%d'\n", pData->errorOnly,
              pData->interleaved);

    if (pData->interleaved == 0 && pData->errorOnly == 0) /*default write*/
    {
        if (getDataErrorDefault(pWrkrData, pReplyRoot, reqmsg, &rendered) != RS_RET_OK) {
            ABORT_FINALIZE(RS_RET_ERR);
        }
    } else {
        /*get correct context.*/
        if (pData->interleaved && pData->errorOnly) {
            if (initializeErrorInterleavedConext(pWrkrData, &ctx) != RS_RET_OK) {
                DBGPRINTF("omelasticsearch: error initializing error interleaved context.\n");
                ABORT_FINALIZE(RS_RET_ERR);
            }

        } else if (pData->errorOnly) {
            if (initializeErrorOnlyConext(pWrkrData, &ctx) != RS_RET_OK) {
                DBGPRINTF("omelasticsearch: error initializing error only context.\n");
                ABORT_FINALIZE(RS_RET_ERR);
            }
        } else if (pData->interleaved) {
            if (initializeInterleavedConext(pWrkrData, &ctx) != RS_RET_OK) {
                DBGPRINTF("omelasticsearch: error initializing error interleaved context.\n");
                ABORT_FINALIZE(RS_RET_ERR);
            }
        } else {
            DBGPRINTF("omelasticsearch: None of the modes match file write. No data to write.\n");
            ABORT_FINALIZE(RS_RET_ERR);
        }

        /*execute context*/
        if (parseRequestAndResponseForContext(pWrkrData, pReplyRoot, reqmsg, &ctx) != RS_RET_OK) {
            DBGPRINTF("omelasticsearch: error creating file content.\n");
            ABORT_FINALIZE(RS_RET_ERR);
        }
        CHKmalloc(rendered = strdup((char *)fjson_object_to_json_string(ctx.errRoot)));
    }


    CHKiRet(getErrFileFd(pData, errFileName, &fdErrFile));

    /* we do not do real error-handling on the err file, as this finally complicates
     * things way to much.
     */
    DBGPRINTF("omelasticsearch: error record: '%s'\n", rendered);
    toWrite = strlen(rendered) + 1;
    /* Note: we overwrite the '\0' terminator with '\n' -- so we avoid
     * caling malloc() -- write() does NOT need '\0'!
     */
    rendered[toWrite - 1] = '\n'; /* NO LONGER A STRING! */
    wrRet = write(fdErrFile, rendered, toWrite);
    if (wrRet != (ssize_t)toWrite) {
        LogError(errno, RS_RET_IO_ERROR, "omelasticsearch: error writing error file %s, write returned %lld",
                 errFileNameForLog(errFileName, logName, sizeof(logName)), (long long)wrRet);
    }

finalize_it:
    if (bMutLocked) pthread_mutex_unlock(&pData->mutErrFile);
    free(checkedName);
    free(rendered);
    fjson_object_put(ctx.errRoot);
    if (ctx.jTokener) json_tokener_free(ctx.jTokener);
    RETiRet;
}


static rsRetVal checkResultBulkmode(wrkrInstanceData_t *pWrkrData, fjson_object *root, uchar *reqmsg) {
    DEFiRet;
    context ctx;
    ctx.errRoot = 0;
    ctx.writeOperation = pWrkrData->pData->writeOperation;
    ctx.ratelimiter = pWrkrData->pData->ratelimiter;
    ctx.retryRuleset = pWrkrData->pData->retryRuleset;
    ctx.statusCheckOnly = 1;
    ctx.jTokener = NULL;
    ctx.pWrkrData = NULL;
    if (pWrkrData->pData->retryFailures) {
        /* retryFailures owns per-item retry routing via retryRuleset. */
        ctx.statusCheckOnly = 0;
        CHKiRet(initializeRetryFailuresContext(pWrkrData, &ctx));
    }
    iRet = parseRequestAndResponseForContext(pWrkrData, &root, reqmsg, &ctx);
    if (iRet != RS_RET_OK) {
        DBGPRINTF("omelasticsearch: error found in elasticsearch reply\n");
        if (iRet != RS_RET_SUSPENDED) ABORT_FINALIZE(RS_RET_DATAFAIL);
    }

finalize_it:
    fjson_object_put(ctx.errRoot);
    if (ctx.jTokener) json_tokener_free(ctx.jTokener);
    RETiRet;
}


static rsRetVal checkResult(wrkrInstanceData_t *pWrkrData, uchar *reqmsg) {
    fjson_object *root;
    fjson_object *status;
    DEFiRet;

    root = fjson_tokener_parse(pWrkrData->reply);
    if (root == NULL) {
        LogMsg(0, RS_RET_ERR, LOG_WARNING, "omelasticsearch: could not parse JSON result");
        ABORT_FINALIZE(RS_RET_ERR);
    }

    if (pWrkrData->pData->bulkmode) {
        iRet = checkResultBulkmode(pWrkrData, root, reqmsg);
    } else {
        if (fjson_object_object_get_ex(root, "status", &status)) {
            iRet = RS_RET_DATAFAIL;
        }
    }

    /* Note: we ignore errors writing the error file, as we cannot handle
     * these in any case.
     */
    if (iRet == RS_RET_DATAFAIL) {
        STATSCOUNTER_INC(indexESFail, mutIndexESFail);
        writeDataError(pWrkrData, pWrkrData->pData, &root, reqmsg);
        iRet = RS_RET_OK; /* we have handled the problem! */
    }

finalize_it:
    if (root != NULL) fjson_object_put(root);
    if (iRet != RS_RET_OK) {
        STATSCOUNTER_INC(indexESFail, mutIndexESFail);
    }
    RETiRet;
}

static void ATTR_NONNULL() initializeBatch(wrkrInstanceData_t *pWrkrData) {
    es_emptyStr(pWrkrData->batch.data);
    pWrkrData->batch.nmemb = 0;
    free(pWrkrData->batch.errFile);
    pWrkrData->batch.errFile = NULL;
}

static rsRetVal ATTR_NONNULL(1, 2)
    curlPost(wrkrInstanceData_t *pWrkrData, uchar *message, int msglen, uchar **tpls, const int nmsgs) {
    CURLcode code;
    CURL *const curl = pWrkrData->curlPostHandle;
    char errbuf[CURL_ERROR_SIZE] = "";
    DEFiRet;

    PTR_ASSERT_SET_TYPE(pWrkrData, WRKR_DATA_TYPE_ES);

    if ((pWrkrData->pData->rebindInterval > -1) && (pWrkrData->nOperations > pWrkrData->pData->rebindInterval)) {
        curl_easy_setopt(curl, CURLOPT_FRESH_CONNECT, 1L);
        pWrkrData->nOperations = 0;
        STATSCOUNTER_INC(rebinds, mutRebinds);
    } else {
        /* by default, reuse existing connections */
        curl_easy_setopt(curl, CURLOPT_FRESH_CONNECT, 0L);
    }
    if ((pWrkrData->pData->rebindInterval > -1) && (pWrkrData->nOperations == pWrkrData->pData->rebindInterval)) {
        curl_easy_setopt(curl, CURLOPT_FORBID_REUSE, 1L);
    } else {
        curl_easy_setopt(curl, CURLOPT_FORBID_REUSE, 0L);
    }

    if (pWrkrData->pData->numServers > 1) {
        /* needs to be called to support ES HA feature */
        CHKiRet(checkConn(pWrkrData));
    }
    pWrkrData->replyLen = 0;
    iRet = setPostURL(pWrkrData, tpls);
    if (iRet == RS_RET_DATAFAIL) {
        /* setPostURL() rejected the message itself before any request was
         * built (a dynamic search index or type rendering to "." or "..").
         * Handle it exactly like checkResult() handles a data failure:
         * count it as failed, write it to the error file if one is
         * configured, and report success to the action engine, so the
         * worker stays ready and later messages are still processed.
         * Note: we ignore errors writing the error file, as we cannot
         * handle these in any case.
         */
        fjson_object *replyRoot = fjson_object_new_object();
        if (replyRoot != NULL) {
            fjson_object_object_add(replyRoot, "error", fjson_object_new_string("message rejected before submission"));
        }
        STATSCOUNTER_INC(indexESFail, mutIndexESFail);
        writeDataError(pWrkrData, pWrkrData->pData, &replyRoot, message);
        if (replyRoot != NULL) fjson_object_put(replyRoot);
        iRet = RS_RET_OK; /* we have handled the problem! */
        FINALIZE;
    }
    CHKiRet(iRet);

    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, (char *)message);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)msglen);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errbuf);
    code = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &pWrkrData->httpStatusCode);
    if (STATSCOUNTER_ENABLED()) {
        double total_time = 0;
        uint64_t total_time_ms;

        /* libcurl exposes total transfer time after every completed attempt. */
        (void)curl_easy_getinfo(curl, CURLINFO_TOTAL_TIME, &total_time);
        total_time_ms = (uint64_t)(total_time * 1000);
        if (total_time_ms == 0) total_time_ms = 1;
        updateRequestDurationStats(total_time_ms);
    }
    DBGPRINTF("curl returned %lld\n", (long long)code);
    if (code != CURLE_OK && code != CURLE_HTTP_RETURNED_ERROR) {
        STATSCOUNTER_INC(indexHTTPReqFail, mutIndexHTTPReqFail);
        STATSCOUNTER_ADD(indexHTTPFail, mutIndexHTTPFail, nmsgs);
        LogError(0, RS_RET_SUSPENDED,
                 "omelasticsearch: we are suspending ourselfs due "
                 "to server failure %lld: %s",
                 (long long)code, errbuf);
        ABORT_FINALIZE(RS_RET_SUSPENDED);
    }

    if (pWrkrData->httpStatusCode == 401 || pWrkrData->httpStatusCode == 403) {
        STATSCOUNTER_INC(indexHTTPReqFail, mutIndexHTTPReqFail);
        STATSCOUNTER_ADD(indexHTTPFail, mutIndexHTTPFail, nmsgs);
        LogError(0, RS_RET_SUSPENDED, "omelasticsearch: authentication failed with status %ld",
                 pWrkrData->httpStatusCode);
        ABORT_FINALIZE(RS_RET_SUSPENDED);
    }

    if (pWrkrData->httpStatusCode >= 500 || pWrkrData->httpStatusCode == 429) {
        STATSCOUNTER_INC(indexHTTPReqFail, mutIndexHTTPReqFail);
        STATSCOUNTER_ADD(indexHTTPFail, mutIndexHTTPFail, nmsgs);
        LogError(0, RS_RET_SUSPENDED, "omelasticsearch: server returned unexpected HTTP status code %ld",
                 pWrkrData->httpStatusCode);
        ABORT_FINALIZE(RS_RET_SUSPENDED);
    }

    if (pWrkrData->pData->rebindInterval > -1) pWrkrData->nOperations++;

    if (pWrkrData->reply == NULL) {
        DBGPRINTF("omelasticsearch: pWrkrData reply==NULL, replyLen = '%d'\n", pWrkrData->replyLen);
    } else {
        DBGPRINTF("omelasticsearch: pWrkrData replyLen = '%d'\n", pWrkrData->replyLen);
        if (pWrkrData->replyLen > 0) {
            pWrkrData->reply[pWrkrData->replyLen] = '\0';
            /* Append 0 Byte if replyLen is above 0 - byte has been reserved in malloc */
        }
        DBGPRINTF("omelasticsearch: pWrkrData reply: '%s'\n", pWrkrData->reply);
        CHKiRet(checkResult(pWrkrData, message));
    }

finalize_it:
    incrementServerIndex(pWrkrData);
    RETiRet;
}

static rsRetVal submitBatch(wrkrInstanceData_t *pWrkrData) {
    char *cstr = NULL;
    DEFiRet;

    CHKmalloc(cstr = es_str2cstr(pWrkrData->batch.data, NULL));
    dbgprintf("omelasticsearch: submitBatch, batch: '%s'\n", cstr);

    pWrkrData->currErrFile = pWrkrData->batch.errFile;
    iRet = curlPost(pWrkrData, (uchar *)cstr, strlen(cstr), NULL, pWrkrData->batch.nmemb);
    pWrkrData->currErrFile = NULL;

finalize_it:
    free(cstr);
    RETiRet;
}

BEGINbeginTransaction
    CODESTARTbeginTransaction;
    if (!pWrkrData->pData->bulkmode) {
        FINALIZE;
    }

    initializeBatch(pWrkrData);
finalize_it:
ENDbeginTransaction

BEGINdoAction
    CODESTARTdoAction;
    STATSCOUNTER_INC(indexSubmit, mutIndexSubmit);

    CHKiRet(validateActionStrings(pWrkrData->pData, ppString));

    if (pWrkrData->pData->bulkmode) {
        const size_t nBytes = computeMessageSize(pWrkrData, ppString[0], ppString);

        /* A bulk reply is written to the error file as one record, so all
         * messages of a batch must share the same dynErrorFile name. Submit
         * the current batch when the name changes. */
        if (pWrkrData->pData->dynErrorFile) {
            const uchar *const errFile = ppString[getErrorFileTplIdx(pWrkrData->pData)];
            if (pWrkrData->batch.nmemb > 0 && ustrcmp(pWrkrData->batch.errFile, errFile)) {
                dbgprintf(
                    "omelasticsearch: dynErrorFile name changed, submitting partial "
                    "batch of %d elements.\n",
                    pWrkrData->batch.nmemb);
                CHKiRet(submitBatch(pWrkrData));
                initializeBatch(pWrkrData);
            }
        }

        /* If max bytes is set and this next message will put us over the limit,
         * submit the current buffer and reset */
        if (pWrkrData->batch.nmemb > 0 && pWrkrData->pData->maxbytes > 0 &&
            es_strlen(pWrkrData->batch.data) + nBytes > pWrkrData->pData->maxbytes) {
            dbgprintf(
                "omelasticsearch: maxbytes limit reached, submitting partial "
                "batch of %d elements.\n",
                pWrkrData->batch.nmemb);
            CHKiRet(submitBatch(pWrkrData));
            initializeBatch(pWrkrData);
        }
        /* set after all batch resets above, including the maxbytes split */
        if (pWrkrData->pData->dynErrorFile && pWrkrData->batch.errFile == NULL) {
            CHKmalloc(pWrkrData->batch.errFile = ustrdup(ppString[getErrorFileTplIdx(pWrkrData->pData)]));
        }
        CHKiRet(buildBatch(pWrkrData, ppString[0], ppString));

        /* If there is only one item in the batch, all previous items have been
         * submitted or this is the first item for this transaction. Return previous
         * committed so that all items leading up to the current (exclusive)
         * are not replayed should a failure occur anywhere else in the transaction. */
        iRet = pWrkrData->batch.nmemb == 1 ? RS_RET_PREVIOUS_COMMITTED : RS_RET_DEFER_COMMIT;
    } else {
        if (pWrkrData->pData->dynErrorFile) {
            pWrkrData->currErrFile = ppString[getErrorFileTplIdx(pWrkrData->pData)];
        }
        iRet = curlPost(pWrkrData, ppString[0], strlen((char *)ppString[0]), ppString, 1);
        pWrkrData->currErrFile = NULL;
    }
finalize_it:
ENDdoAction


BEGINendTransaction
    CODESTARTendTransaction;
    /* End Transaction only if batch data is not empty */
    if (pWrkrData->batch.data != NULL && pWrkrData->batch.nmemb > 0) {
        CHKiRet(submitBatch(pWrkrData));
    } else {
        dbgprintf(
            "omelasticsearch: endTransaction, pWrkrData->batch.data is NULL, "
            "nothing to send. \n");
    }
finalize_it:
ENDendTransaction

static rsRetVal computeAuthHeader(char *uid, char *pwd, uchar **authBuf) {
    int r;
    DEFiRet;

    es_str_t *auth = es_newStr(1024);
    if (auth == NULL) {
        LogError(0, RS_RET_OUT_OF_MEMORY,
                 "omelasticsearch: failed to allocate es_str auth for auth header construction");
        ABORT_FINALIZE(RS_RET_ERR);
    }

    r = es_addBuf(&auth, uid, strlen(uid));
    if (r == 0) r = es_addChar(&auth, ':');
    if (r == 0 && pwd != NULL) r = es_addBuf(&auth, pwd, strlen(pwd));
    if (r == 0) *authBuf = (uchar *)es_str2cstr(auth, NULL);

    if (r != 0 || *authBuf == NULL) {
        LogError(0, RS_RET_ERR, "omelasticsearch: failed to build auth header\n");
        ABORT_FINALIZE(RS_RET_ERR);
    }

finalize_it:
    if (auth != NULL) es_deleteStr(auth);
    RETiRet;
}

static const struct {
    const char *name;
    long curlver;
} tlsVersionMap[] = {
#if LIBCURL_VERSION_NUM >= 0x072200
    {"TLSv1.2", CURL_SSLVERSION_TLSv1_2},
#endif
#if LIBCURL_VERSION_NUM >= 0x073400
    {"TLSv1.3", CURL_SSLVERSION_TLSv1_3},
#endif
    {NULL, 0}};

static void ATTR_NONNULL() curlSetupTlsOptions(instanceData *const pData, CURL *const handle) {
    if (pData->allowUnsignedCerts) curl_easy_setopt(handle, CURLOPT_SSL_VERIFYPEER, 0L);
    if (pData->skipVerifyHost) curl_easy_setopt(handle, CURLOPT_SSL_VERIFYHOST, 0L);
    if (pData->caCertFile) curl_easy_setopt(handle, CURLOPT_CAINFO, pData->caCertFile);
    if (pData->myCertFile) curl_easy_setopt(handle, CURLOPT_SSLCERT, pData->myCertFile);
    if (pData->myPrivKeyFile) curl_easy_setopt(handle, CURLOPT_SSLKEY, pData->myPrivKeyFile);
    if (pData->tlsVersion) {
        long ver = CURL_SSLVERSION_DEFAULT;
        for (size_t i = 0; tlsVersionMap[i].name != NULL; i++) {
            if (!strcmp((char *)pData->tlsVersion, tlsVersionMap[i].name)) {
                ver = tlsVersionMap[i].curlver;
                break;
            }
        }
        curl_easy_setopt(handle, CURLOPT_SSLVERSION, ver);
    }
#if LIBCURL_VERSION_NUM >= 0x073D00
    if (pData->tlsCipherSuites) curl_easy_setopt(handle, CURLOPT_TLS13_CIPHERS, (char *)pData->tlsCipherSuites);
#endif
#if LIBCURL_VERSION_NUM >= 0x074900
    if (pData->tlsKeyExchangeGroups)
        curl_easy_setopt(handle, CURLOPT_SSL_EC_CURVES, (char *)pData->tlsKeyExchangeGroups);
#endif
}

static void ATTR_NONNULL() curlSetupCommon(wrkrInstanceData_t *const pWrkrData, CURL *const handle) {
    PTR_ASSERT_SET_TYPE(pWrkrData, WRKR_DATA_TYPE_ES);
    curl_easy_setopt(handle, CURLOPT_HTTPHEADER, pWrkrData->curlHeader);
    curl_easy_setopt(handle, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, curlResult);
    curl_easy_setopt(handle, CURLOPT_WRITEDATA, pWrkrData);
    curlSetupTlsOptions(pWrkrData->pData, handle);
    if (pWrkrData->pData->authBuf != NULL) {
        curl_easy_setopt(handle, CURLOPT_USERPWD, pWrkrData->pData->authBuf);
        curl_easy_setopt(handle, CURLOPT_PROXYAUTH, CURLAUTH_ANY);
    }
    /* uncomment for in-dept debuggung:
    curl_easy_setopt(handle, CURLOPT_VERBOSE, TRUE); */
}

static void ATTR_NONNULL() curlCheckConnSetup(wrkrInstanceData_t *const pWrkrData) {
    PTR_ASSERT_SET_TYPE(pWrkrData, WRKR_DATA_TYPE_ES);
    curlSetupCommon(pWrkrData, pWrkrData->curlCheckConnHandle);
    curl_easy_setopt(pWrkrData->curlCheckConnHandle, CURLOPT_TIMEOUT_MS, pWrkrData->pData->healthCheckTimeout);
}

static void ATTR_NONNULL(1) curlPostSetup(wrkrInstanceData_t *const pWrkrData) {
    PTR_ASSERT_SET_TYPE(pWrkrData, WRKR_DATA_TYPE_ES);
    curlSetupCommon(pWrkrData, pWrkrData->curlPostHandle);
    curl_easy_setopt(pWrkrData->curlPostHandle, CURLOPT_POST, 1L);
    curl_easy_setopt(pWrkrData->curlPostHandle, CURLOPT_TIMEOUT_MS, pWrkrData->pData->indexTimeout);

    CURLcode cRet;
    /* Enable TCP keep-alive for idle reusable bulk POST connections. */
    cRet = curl_easy_setopt(pWrkrData->curlPostHandle, CURLOPT_TCP_KEEPALIVE, 1L);
    if (cRet != CURLE_OK) DBGPRINTF("omelasticsearch: curlPostSetup unknown option CURLOPT_TCP_KEEPALIVE\n");
    cRet = curl_easy_setopt(pWrkrData->curlPostHandle, CURLOPT_TCP_KEEPIDLE, 120L);
    if (cRet != CURLE_OK) DBGPRINTF("omelasticsearch: curlPostSetup unknown option CURLOPT_TCP_KEEPIDLE\n");
    cRet = curl_easy_setopt(pWrkrData->curlPostHandle, CURLOPT_TCP_KEEPINTVL, 60L);
    if (cRet != CURLE_OK) DBGPRINTF("omelasticsearch: curlPostSetup unknown option CURLOPT_TCP_KEEPINTVL\n");
}

#define CONTENT_JSON "Content-Type: application/json; charset=utf-8"

static rsRetVal ATTR_NONNULL() curlSetup(wrkrInstanceData_t *const pWrkrData) {
    DEFiRet;
    pWrkrData->curlHeader = curl_slist_append(NULL, CONTENT_JSON);
    if (pWrkrData->curlHeader == NULL) {
        LogError(0, RS_RET_OUT_OF_MEMORY, "omelasticsearch: failed to allocate curl header for content-type");
        ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
    }
    if (pWrkrData->pData->apiKeyHeader != NULL) {
        HEADER *const tmp = curl_slist_append(pWrkrData->curlHeader, (const char *)pWrkrData->pData->apiKeyHeader);
        if (tmp == NULL) {
            LogError(0, RS_RET_OUT_OF_MEMORY, "omelasticsearch: failed to allocate curl header for api key");
            ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
        }
        pWrkrData->curlHeader = tmp;
    }
    CHKmalloc(pWrkrData->curlPostHandle = curl_easy_init());
    ;
    curlPostSetup(pWrkrData);

    CHKmalloc(pWrkrData->curlCheckConnHandle = curl_easy_init());
    curlCheckConnSetup(pWrkrData);

finalize_it:
    if (iRet != RS_RET_OK && pWrkrData->curlPostHandle != NULL) {
        curl_easy_cleanup(pWrkrData->curlPostHandle);
        pWrkrData->curlPostHandle = NULL;
    }
    RETiRet;
}

static void ATTR_NONNULL() setInstParamDefaults(instanceData *const pData) {
    pData->serverBaseUrls = NULL;
    pData->defaultPort = 9200;
    pData->healthCheckTimeout = 3500;
    pData->indexTimeout = 0;
    pData->uid = NULL;
    pData->pwd = NULL;
    pData->authBuf = NULL;
    pData->apiKey = NULL;
    pData->apiKeyHeader = NULL;
    pData->searchIndex = NULL;
    pData->searchType = OMES_SEARCHTYPE_DEFAULT;
    pData->pipelineName = NULL;
    pData->dynPipelineName = 0;
    pData->skipPipelineIfEmpty = 0;
    pData->parent = NULL;
    pData->timeout = NULL;
    pData->dynSrchIdx = 0;
    pData->dynSrchType = 0;
    pData->dynParent = 0;
    pData->iNumTpls = 1;
    pData->useHttps = 0;
    pData->bulkmode = 0;
    pData->maxbytes = 104857600;  // 100 MB Is the default max message size that ships with ElasticSearch
    pData->allowUnsignedCerts = 0;
    pData->skipVerifyHost = 0;
    pData->tplName = NULL;
    pData->errorFile = NULL;
    pData->dynErrorFile = 0;
    pData->dynErrorFileCacheSize = DFLT_DYN_ERRFILE_CACHE_SIZE;
    pData->errFileBasePath = NULL;
    pData->errFileCache = NULL;
    pData->errFileCacheClock = 0;
    pData->errorOnly = 0;
    pData->interleaved = 0;
    pData->dynBulkId = 0;
    pData->bulkId = NULL;
    pData->caCertFile = NULL;
    pData->myCertFile = NULL;
    pData->myPrivKeyFile = NULL;
    pData->tlsVersion = NULL;
    pData->tlsCipherSuites = NULL;
    pData->tlsKeyExchangeGroups = NULL;
    pData->writeOperation = ES_WRITE_INDEX;
    pData->retryFailures = 0;
    pData->ratelimitBurst = -1;
    pData->ratelimitInterval = -1;
    pData->ratelimiter = NULL;
    pData->pszRatelimitName = NULL;
    pData->retryRulesetName = NULL;
    pData->retryRuleset = NULL;
    pData->rebindInterval = DEFAULT_REBIND_INTERVAL;
    pData->detectedMajorVersion = -1;
    pData->detectedMinorVersion = -1;
    pData->detectedPatchVersion = -1;
    pData->detectedVersionString = NULL;
    pData->targetPlatform = OMES_PLATFORM_UNKNOWN;
}

BEGINnewActInst
    struct cnfparamvals *pvals;
    char *serverParam = NULL;
    struct cnfarray *servers = NULL;
    int i;
    int iNumTpls;
    FILE *fp;

    CODESTARTnewActInst;
    if ((pvals = nvlstGetParams(lst, &actpblk, NULL)) == NULL) {
        ABORT_FINALIZE(RS_RET_MISSING_CNFPARAMS);
    }

    CHKiRet(createInstance(&pData));
    setInstParamDefaults(pData);

    for (i = 0; i < actpblk.nParams; ++i) {
        if (!pvals[i].bUsed) continue;
        if (!strcmp(actpblk.descr[i].name, "server")) {
            servers = pvals[i].val.d.ar;
        } else if (!strcmp(actpblk.descr[i].name, "errorfile")) {
            CHKmalloc(pData->errorFile = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "dynerrorfile")) {
            pData->dynErrorFile = pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "dynerrorfilecachesize")) {
            pData->dynErrorFileCacheSize = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "erroronly")) {
            pData->errorOnly = pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "interleaved")) {
            pData->interleaved = pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "serverport")) {
            pData->defaultPort = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "healthchecktimeout")) {
            pData->healthCheckTimeout = (long)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "indextimeout")) {
            pData->indexTimeout = (long)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "uid")) {
            CHKmalloc(pData->uid = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "pwd")) {
            CHKmalloc(pData->pwd = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "apikey")) {
            CHKmalloc(pData->apiKey = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "searchindex")) {
            CHKmalloc(pData->searchIndex = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "searchtype")) {
            LogMsg(0, RS_RET_DEPRECATED, LOG_WARNING,
                   "omelasticsearch: parameter 'searchType' is deprecated because "
                   "Elasticsearch mapping types are obsolete; remove this parameter "
                   "for Elasticsearch 8 and later");
            CHKmalloc(pData->searchType = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "pipelinename")) {
            CHKmalloc(pData->pipelineName = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "dynpipelinename")) {
            pData->dynPipelineName = pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "skippipelineifempty")) {
            pData->skipPipelineIfEmpty = pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "parent")) {
            CHKmalloc(pData->parent = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "dynsearchindex")) {
            pData->dynSrchIdx = pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "dynsearchtype")) {
            pData->dynSrchType = pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "dynparent")) {
            pData->dynParent = pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "bulkmode")) {
            pData->bulkmode = pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "maxbytes")) {
            pData->maxbytes = (size_t)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "allowunsignedcerts")) {
            pData->allowUnsignedCerts = pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "skipverifyhost")) {
            pData->skipVerifyHost = pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "timeout")) {
            CHKmalloc(pData->timeout = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "usehttps")) {
            pData->useHttps = pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "template")) {
            CHKmalloc(pData->tplName = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "dynbulkid")) {
            pData->dynBulkId = pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "bulkid")) {
            CHKmalloc(pData->bulkId = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "tls.cacert")) {
            CHKmalloc(pData->caCertFile = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
            fp = fopen((const char *)pData->caCertFile, "r");
            if (fp == NULL) {
                LogError(errno, RS_RET_NO_FILE_ACCESS, "error: 'tls.cacert' file %s couldn't be accessed",
                         pData->caCertFile);
            } else {
                fclose(fp);
            }
        } else if (!strcmp(actpblk.descr[i].name, "tls.mycert")) {
            CHKmalloc(pData->myCertFile = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
            fp = fopen((const char *)pData->myCertFile, "r");
            if (fp == NULL) {
                LogError(errno, RS_RET_NO_FILE_ACCESS, "error: 'tls.mycert' file %s couldn't be accessed",
                         pData->myCertFile);
            } else {
                fclose(fp);
            }
        } else if (!strcmp(actpblk.descr[i].name, "tls.myprivkey")) {
            CHKmalloc(pData->myPrivKeyFile = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
            fp = fopen((const char *)pData->myPrivKeyFile, "r");
            if (fp == NULL) {
                LogError(errno, RS_RET_NO_FILE_ACCESS, "error: 'tls.myprivkey' file %s couldn't be accessed",
                         pData->myPrivKeyFile);
            } else {
                fclose(fp);
            }
        } else if (!strcmp(actpblk.descr[i].name, "tls.tlsversion")) {
            char *ver;
            int known;
            CHKmalloc(ver = es_str2cstr(pvals[i].val.d.estr, NULL));
            known = 0;
            for (size_t j = 0; tlsVersionMap[j].name != NULL; j++) {
                if (!strcmp(ver, tlsVersionMap[j].name)) {
                    known = 1;
                    break;
                }
            }
            if (!known) {
                LogError(0, RS_RET_PARAM_ERROR,
                         "omelasticsearch: unknown tls.tlsversion '%s'; accepted: TLSv1.2, TLSv1.3", ver);
                free(ver);
                ABORT_FINALIZE(RS_RET_PARAM_ERROR);
            }
            pData->tlsVersion = (uchar *)ver;
        } else if (!strcmp(actpblk.descr[i].name, "tls.ciphersuites")) {
            CHKmalloc(pData->tlsCipherSuites = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
#if LIBCURL_VERSION_NUM < 0x073D00
            LogMsg(0, RS_RET_OK, LOG_WARNING,
                   "omelasticsearch: tls.ciphersuites set but libcurl < 7.61 was used at build time; "
                   "option will be ignored");
#endif
        } else if (!strcmp(actpblk.descr[i].name, "tls.keyexchangegroups")) {
            CHKmalloc(pData->tlsKeyExchangeGroups = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
#if LIBCURL_VERSION_NUM < 0x074900
            LogMsg(0, RS_RET_OK, LOG_WARNING,
                   "omelasticsearch: tls.keyexchangegroups set but libcurl < 7.73 was used at build time; "
                   "option will be ignored");
#endif
        } else if (!strcmp(actpblk.descr[i].name, "writeoperation")) {
            char *writeop;
            CHKmalloc(writeop = es_str2cstr(pvals[i].val.d.estr, NULL));
            if (writeop && !strcmp(writeop, "create")) {
                pData->writeOperation = ES_WRITE_CREATE;
            } else if (writeop && !strcmp(writeop, "index")) {
                pData->writeOperation = ES_WRITE_INDEX;
            } else if (writeop) {
                LogError(0, RS_RET_CONFIG_ERROR,
                         "omelasticsearch: invalid value '%s' for writeoperation: "
                         "must be one of 'index' or 'create' - using default value 'index'",
                         writeop);
                pData->writeOperation = ES_WRITE_INDEX;
            }
            free(writeop);
        } else if (!strcmp(actpblk.descr[i].name, "retryfailures")) {
            pData->retryFailures = pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "ratelimit.burst")) {
            pData->ratelimitBurst = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "ratelimit.interval")) {
            pData->ratelimitInterval = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "ratelimit.name")) {
            CHKmalloc(pData->pszRatelimitName = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "retryruleset")) {
            CHKmalloc(pData->retryRulesetName = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "rebindinterval")) {
            pData->rebindInterval = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "esversion.major")) {
            pData->esVersion = pvals[i].val.d.n;
        } else {
            LogError(0, RS_RET_INTERNAL_ERROR,
                     "omelasticsearch: program error, "
                     "non-handled param '%s'",
                     actpblk.descr[i].name);
        }
    }

    if (pData->pszRatelimitName != NULL) {
        if (pData->ratelimitInterval != -1 || pData->ratelimitBurst != -1) {
            LogError(0, RS_RET_INVALID_PARAMS,
                     "omelasticsearch: ratelimit.name is mutually exclusive with "
                     "ratelimit.interval and ratelimit.burst - using ratelimit.name");
        }
        pData->ratelimitInterval = 0;
        pData->ratelimitBurst = 0;
    } else {
        if (pData->ratelimitInterval == -1) pData->ratelimitInterval = 600;
        if (pData->ratelimitBurst == -1) pData->ratelimitBurst = 20000;
    }

    if (pData->apiKey != NULL && (pData->uid != NULL || pData->pwd != NULL)) {
        LogError(0, RS_RET_CONFIG_ERROR,
                 "omelasticsearch: apikey cannot be combined with uid/pwd "
                 "- action definition invalid");
        ABORT_FINALIZE(RS_RET_CONFIG_ERROR);
    }

    if (pData->apiKey != NULL) {
        es_str_t *header = es_newStr(64);
        if (header == NULL) {
            LogError(0, RS_RET_OUT_OF_MEMORY, "omelasticsearch: failed to allocate buffer for api key header");
            ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
        }

        if (es_addBuf(&header, "Authorization: ApiKey ", sizeof("Authorization: ApiKey ") - 1) == 0 &&
            es_addBuf(&header, (char *)pData->apiKey, strlen((char *)pData->apiKey)) == 0) {
            pData->apiKeyHeader = (uchar *)es_str2cstr(header, NULL);
        }

        es_deleteStr(header);

        if (pData->apiKeyHeader == NULL) {
            LogError(0, RS_RET_OUT_OF_MEMORY, "omelasticsearch: failed to build api key header");
            ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
        }
    }

    if (pData->pwd != NULL && pData->uid == NULL) {
        LogError(0, RS_RET_UID_MISSING,
                 "omelasticsearch: password is provided, but no uid "
                 "- action definition invalid");
        ABORT_FINALIZE(RS_RET_UID_MISSING);
    }
    if (pData->dynSrchIdx && pData->searchIndex == NULL) {
        LogError(0, RS_RET_CONFIG_ERROR,
                 "omelasticsearch: requested dynamic search index, but no "
                 "name for index template given - action definition invalid");
        ABORT_FINALIZE(RS_RET_CONFIG_ERROR);
    }
    if (pData->dynSrchType && pData->searchType == NULL) {
        LogError(0, RS_RET_CONFIG_ERROR,
                 "omelasticsearch: requested dynamic search type, but no "
                 "name for type template given - action definition invalid");
        ABORT_FINALIZE(RS_RET_CONFIG_ERROR);
    }
    if (pData->dynParent && pData->parent == NULL) {
        LogError(0, RS_RET_CONFIG_ERROR,
                 "omelasticsearch: requested dynamic parent, but no "
                 "name for parent template given - action definition invalid");
        ABORT_FINALIZE(RS_RET_CONFIG_ERROR);
    }
    if (pData->dynBulkId && pData->bulkId == NULL) {
        LogError(0, RS_RET_CONFIG_ERROR,
                 "omelasticsearch: requested dynamic bulkid, but no "
                 "name for bulkid template given - action definition invalid");
        ABORT_FINALIZE(RS_RET_CONFIG_ERROR);
    }
    if (pData->dynPipelineName && pData->pipelineName == NULL) {
        LogError(0, RS_RET_CONFIG_ERROR,
                 "omelasticsearch: requested dynamic pipeline name, but no "
                 "name for pipelineName template given - action definition invalid");
        ABORT_FINALIZE(RS_RET_CONFIG_ERROR);
    }
    if (pData->dynErrorFile && pData->errorFile == NULL) {
        LogError(0, RS_RET_CONFIG_ERROR,
                 "omelasticsearch: requested dynamic error file, but no "
                 "name for errorFile template given - action definition invalid");
        ABORT_FINALIZE(RS_RET_CONFIG_ERROR);
    }
    if (pData->dynErrorFile) {
        if (pData->dynErrorFileCacheSize > MAX_DYN_ERRFILE_CACHE_SIZE) {
            LogError(0, RS_RET_CONFIG_ERROR,
                     "omelasticsearch: dynErrorFileCacheSize %d is larger than the maximum of %d, "
                     "using the maximum",
                     pData->dynErrorFileCacheSize, MAX_DYN_ERRFILE_CACHE_SIZE);
            pData->dynErrorFileCacheSize = MAX_DYN_ERRFILE_CACHE_SIZE;
        }
        CHKmalloc(pData->errFileCache = calloc(pData->dynErrorFileCacheSize, sizeof(errFileCacheEntry_t)));
        for (i = 0; i < pData->dynErrorFileCacheSize; ++i) {
            pData->errFileCache[i].fd = -1;
        }
    }

    if (pData->uid != NULL && pData->apiKey == NULL)
        CHKiRet(computeAuthHeader((char *)pData->uid, (char *)pData->pwd, &pData->authBuf));

    pData->iNumTpls = getTemplateCount(pData);
    DBGPRINTF("omelasticsearch: requesting %d templates\n", pData->iNumTpls);
    CODE_STD_STRING_REQUESTnewActInst(pData->iNumTpls);

    CHKiRet(OMSRsetEntry(*ppOMSR, 0, (uchar *)strdup((pData->tplName == NULL) ? " StdJSONFmt" : (char *)pData->tplName),
                         OMSR_NO_RQD_TPL_OPTS));


    /* we need to request additional templates. If we have a dynamic search index,
     * it will always be string 1. Type may be 1 or 2, depending on whether search
     * index is dynamic as well. Rule needs to be followed throughout the module.
     */
    iNumTpls = 1;
    if (pData->dynSrchIdx) {
        CHKiRet(OMSRsetEntry(*ppOMSR, iNumTpls, ustrdup(pData->searchIndex), OMSR_NO_RQD_TPL_OPTS));
        ++iNumTpls;
    }
    if (pData->dynSrchType) {
        CHKiRet(OMSRsetEntry(*ppOMSR, iNumTpls, ustrdup(pData->searchType), OMSR_NO_RQD_TPL_OPTS));
        ++iNumTpls;
    }
    if (pData->dynParent) {
        CHKiRet(OMSRsetEntry(*ppOMSR, iNumTpls, ustrdup(pData->parent), OMSR_NO_RQD_TPL_OPTS));
        ++iNumTpls;
    }
    if (pData->dynBulkId) {
        CHKiRet(OMSRsetEntry(*ppOMSR, iNumTpls, ustrdup(pData->bulkId), OMSR_NO_RQD_TPL_OPTS));
        ++iNumTpls;
    }
    if (pData->dynPipelineName) {
        CHKiRet(OMSRsetEntry(*ppOMSR, iNumTpls, ustrdup(pData->pipelineName), OMSR_NO_RQD_TPL_OPTS));
        ++iNumTpls;
    }
    /* must be last, see getErrorFileTplIdx() */
    if (pData->dynErrorFile) {
        CHKiRet(OMSRsetEntry(*ppOMSR, iNumTpls, ustrdup(pData->errorFile), OMSR_TPL_AS_DYNAFILE));
        ++iNumTpls;
    }


    if (servers != NULL) {
        pData->numServers = servers->nmemb;
        pData->serverBaseUrls = malloc(servers->nmemb * sizeof(uchar *));
        if (pData->serverBaseUrls == NULL) {
            LogError(0, RS_RET_ERR,
                     "omelasticsearch: unable to allocate buffer "
                     "for ElasticSearch server configuration.");
            ABORT_FINALIZE(RS_RET_ERR);
        }

        for (i = 0; i < servers->nmemb; ++i) {
            serverParam = es_str2cstr(servers->arr[i], NULL);
            if (serverParam == NULL) {
                LogError(0, RS_RET_ERR,
                         "omelasticsearch: unable to allocate buffer "
                         "for ElasticSearch server configuration.");
                ABORT_FINALIZE(RS_RET_ERR);
            }
            /* Remove a trailing slash if it exists */
            const size_t serverParamLastChar = strlen(serverParam) - 1;
            if (serverParam[serverParamLastChar] == '/') {
                serverParam[serverParamLastChar] = '\0';
            }
            CHKiRet(computeBaseUrl(serverParam, pData->defaultPort, pData->useHttps, pData->serverBaseUrls + i));
            free(serverParam);
            serverParam = NULL;
        }
    } else {
        LogMsg(0, RS_RET_OK, LOG_WARNING, "omelasticsearch: No servers specified, using localhost");
        pData->numServers = 1;
        pData->serverBaseUrls = malloc(sizeof(uchar *));
        if (pData->serverBaseUrls == NULL) {
            LogError(0, RS_RET_ERR,
                     "omelasticsearch: unable to allocate buffer "
                     "for ElasticSearch server configuration.");
            ABORT_FINALIZE(RS_RET_ERR);
        }
        CHKiRet(computeBaseUrl("localhost", pData->defaultPort, pData->useHttps, pData->serverBaseUrls));
    }

    if (pData->retryFailures) {
        if (pData->pszRatelimitName != NULL) {
            CHKiRet(ratelimitNewFromConfig(&pData->ratelimiter, loadModConf->pConf, (char *)pData->pszRatelimitName,
                                           "omelasticsearch", NULL));
        } else {
            CHKiRet(ratelimitNew(&pData->ratelimiter, "omelasticsearch", NULL));
            ratelimitSetLinuxLike(pData->ratelimiter, (unsigned)pData->ratelimitInterval,
                                  (unsigned)pData->ratelimitBurst);
        }
        ratelimitSetNoTimeCache(pData->ratelimiter);
        /* All workers of this action submit to the retry ruleset through it. */
        ratelimitSetThreadSafe(pData->ratelimiter);
    }

    /* node created, let's add to list of instance configs for the module */
    if (loadModConf->tail == NULL) {
        loadModConf->tail = loadModConf->root = pData;
    } else {
        loadModConf->tail->next = pData;
        loadModConf->tail = pData;
    }

    CODE_STD_FINALIZERnewActInst;
    cnfparamvalsDestruct(pvals, &actpblk);
    if (serverParam) free(serverParam);
ENDnewActInst


BEGINbeginCnfLoad
    CODESTARTbeginCnfLoad;
    loadModConf = pModConf;
    pModConf->pConf = pConf;
    pModConf->root = pModConf->tail = NULL;
ENDbeginCnfLoad


BEGINendCnfLoad
    CODESTARTendCnfLoad;
    loadModConf = NULL; /* done loading */
ENDendCnfLoad


BEGINcheckCnf
    instanceConf_t *inst;
    CODESTARTcheckCnf;
    for (inst = pModConf->root; inst != NULL; inst = inst->next) {
        ruleset_t *pRuleset;
        rsRetVal localRet;

        localRet = detectTargetPlatformAndVersion(inst);
        if (localRet == RS_RET_OUT_OF_MEMORY) {
            ABORT_FINALIZE(localRet);
        }
        if (localRet != RS_RET_OK) {
            const char *target;
            if (inst->serverBaseUrls != NULL && inst->numServers > 0) {
                target = (const char *)inst->serverBaseUrls[0];
            } else {
                target = "configured server(s)";
            }
            LogMsg(0, localRet, LOG_WARNING,
                   "omelasticsearch: platform detection failed for %s, continuing with defaults", target);
        }
        CHKiRet(applyVersionRequirements(inst));

        if (inst->retryRulesetName) {
            localRet = ruleset.GetRuleset(pModConf->pConf, &pRuleset, inst->retryRulesetName);
            if (localRet == RS_RET_NOT_FOUND) {
                LogError(0, localRet,
                         "omelasticsearch: retryruleset '%s' not found - "
                         "no retry ruleset will be used",
                         inst->retryRulesetName);
            } else {
                inst->retryRuleset = pRuleset;
            }
        }
    }
finalize_it:
ENDcheckCnf


BEGINactivateCnf
    CODESTARTactivateCnf;
ENDactivateCnf


BEGINfreeCnf
    CODESTARTfreeCnf;
ENDfreeCnf


/* The dynErrorFile name is built from message data. Like omfile dynaFile,
 * derive the fixed leading directory of the template; rendered names must
 * stay below it. As this is a new feature without legacy configurations,
 * a template without such a directory is rejected.
 */
BEGINsetActionInfo
    CODESTARTsetActionInfo;
    if (pData->dynErrorFile) {
        const struct template *const pTpl = pAction->ppTpl[getErrorFileTplIdx(pData)];
        if (!dynafilePathTplIsInspectable(pTpl)) {
            LogError(0, RS_RET_CONFIG_ERROR,
                     "omelasticsearch: dynErrorFile template '%s' uses a template type that cannot be "
                     "inspected for path traversal; use type=\"string\" or type=\"list\"",
                     pData->errorFile);
            ABORT_FINALIZE(RS_RET_CONFIG_ERROR);
        }
        free(pData->errFileBasePath);
        pData->errFileBasePath = NULL;
        CHKiRet(dynafilePathDeriveBase(pTpl, &pData->errFileBasePath));
        if (pData->errFileBasePath == NULL) {
            LogError(0, RS_RET_CONFIG_ERROR,
                     "omelasticsearch: dynErrorFile template '%s' has no fixed leading directory; "
                     "start the template with a directory such as /var/log/",
                     pData->errorFile);
            ABORT_FINALIZE(RS_RET_CONFIG_ERROR);
        }
        /* The lexical containment check is a second line of defense
         * only. Unlike omfile dynaFile, which keeps unprotected templates
         * for backward compatibility, a new feature only accepts templates
         * whose message-derived fields are sanitized by secpath-replace or
         * secpath-drop. In compatibility.defaults.secure="strict" mode,
         * tplNoteUse() has already applied secpath-replace to such fields.
         */
        if (tplNeedsDynafileSecureDefault(pTpl)) {
            LogError(0, RS_RET_CONFIG_ERROR,
                     "omelasticsearch: dynErrorFile template '%s' has fields without secure path "
                     "handling; add the secpath-replace or secpath-drop option (string templates) or "
                     "securePath=\"replace\" or \"drop\" (list templates) to every property, or use "
                     "global(compatibility.defaults.secure=\"strict\")",
                     pData->errorFile);
            ABORT_FINALIZE(RS_RET_CONFIG_ERROR);
        }
    }
finalize_it:
ENDsetActionInfo


BEGINdoHUP
    CODESTARTdoHUP;
    pthread_mutex_lock(&pData->mutErrFile);
    if (pData->fdErrFile != -1) {
        close(pData->fdErrFile);
        pData->fdErrFile = -1;
    }
    closeDynErrFiles(pData);
    pthread_mutex_unlock(&pData->mutErrFile);
ENDdoHUP


BEGINmodExit
    CODESTARTmodExit;
    if (pInputName != NULL) prop.Destruct(&pInputName);
    curl_global_cleanup();
    statsobj.Destruct(&indexStats);
    objRelease(statsobj, CORE_COMPONENT);
    objRelease(prop, CORE_COMPONENT);
    objRelease(ruleset, CORE_COMPONENT);
ENDmodExit

NO_LEGACY_CONF_parseSelectorAct

    /* Local sources retain the same output WID throughout doAction/endTransaction:
     * curl handles, partial bulk buffers and replies remain worker-private. The
     * error file is already instance-mutex protected. Retry reinjection is an
     * explicit graph edge, exposed separately for dependency/cycle validation. */
    static rsRetVal
    local_queue_check_action(void *const instance) {
    (void)instance;
    return RS_RET_OK;
}

static rsRetVal local_queue_get_retry_ruleset(void *const instance, ruleset_t **const target) {
    const instanceData *const pData = instance;
    *target = pData->retryRuleset;
    return pData->retryFailures ? RS_RET_OK : RS_RET_NOT_FOUND;
}

BEGINqueryEtryPt
    CODESTARTqueryEtryPt;
    if (!strcmp((char *)name, "localQueueCheckAction")) *pEtryPoint = (rsRetVal(*)())local_queue_check_action;
    if (!strcmp((char *)name, "localQueueGetRetryRuleset")) *pEtryPoint = (rsRetVal(*)())local_queue_get_retry_ruleset;
    CODEqueryEtryPt_STD_OMOD_QUERIES;
    CODEqueryEtryPt_STD_OMOD8_QUERIES;
    CODEqueryEtryPt_IsCompatibleWithFeature_IF_OMOD_QUERIES;
    CODEqueryEtryPt_STD_CONF2_OMOD_QUERIES;
    CODEqueryEtryPt_SetActionInfo_IF_OMOD_QUERIES;
    CODEqueryEtryPt_doHUP CODEqueryEtryPt_TXIF_OMOD_QUERIES /* we support the transactional interface! */
        CODEqueryEtryPt_STD_CONF2_QUERIES;
ENDqueryEtryPt


BEGINmodInit()
    CODESTARTmodInit;
    *ipIFVersProvided = CURR_MOD_IF_VERSION; /* we only support the current interface specification */
    CODEmodInit_QueryRegCFSLineHdlr CHKiRet(objUse(statsobj, CORE_COMPONENT));
    CHKiRet(objUse(prop, CORE_COMPONENT));
    CHKiRet(objUse(ruleset, CORE_COMPONENT));

    if (curl_global_init(CURL_GLOBAL_ALL) != 0) {
        LogError(0, RS_RET_OBJ_CREATION_FAILED, "CURL fail. -elasticsearch indexing disabled");
        ABORT_FINALIZE(RS_RET_OBJ_CREATION_FAILED);
    }

    /* support statistics gathering */
    CHKiRet(statsobj.Construct(&indexStats));
    CHKiRet(statsobj.SetName(indexStats, (uchar *)"omelasticsearch"));
    CHKiRet(statsobj.SetOrigin(indexStats, (uchar *)"omelasticsearch"));
    STATSCOUNTER_INIT(indexSubmit, mutIndexSubmit);
    CHKiRet(statsobj.AddCounter(indexStats, (uchar *)"submitted", ctrType_IntCtr, CTR_FLAG_RESETTABLE, &indexSubmit));
    STATSCOUNTER_INIT(indexHTTPFail, mutIndexHTTPFail);
    CHKiRet(
        statsobj.AddCounter(indexStats, (uchar *)"failed.http", ctrType_IntCtr, CTR_FLAG_RESETTABLE, &indexHTTPFail));
    STATSCOUNTER_INIT(indexHTTPReqFail, mutIndexHTTPReqFail);
    CHKiRet(statsobj.AddCounter(indexStats, (uchar *)"failed.httprequests", ctrType_IntCtr, CTR_FLAG_RESETTABLE,
                                &indexHTTPReqFail));
    STATSCOUNTER_INIT(checkConnFail, mutCheckConnFail);
    CHKiRet(statsobj.AddCounter(indexStats, (uchar *)"failed.checkConn", ctrType_IntCtr, CTR_FLAG_RESETTABLE,
                                &checkConnFail));
    STATSCOUNTER_INIT(indexESFail, mutIndexESFail);
    CHKiRet(statsobj.AddCounter(indexStats, (uchar *)"failed.es", ctrType_IntCtr, CTR_FLAG_RESETTABLE, &indexESFail));
    STATSCOUNTER_INIT(indexSuccess, mutIndexSuccess);
    CHKiRet(statsobj.AddCounter(indexStats, (uchar *)"response.success", ctrType_IntCtr, CTR_FLAG_RESETTABLE,
                                &indexSuccess));
    STATSCOUNTER_INIT(indexBadResponse, mutIndexBadResponse);
    CHKiRet(statsobj.AddCounter(indexStats, (uchar *)"response.bad", ctrType_IntCtr, CTR_FLAG_RESETTABLE,
                                &indexBadResponse));
    STATSCOUNTER_INIT(indexDuplicate, mutIndexDuplicate);
    CHKiRet(statsobj.AddCounter(indexStats, (uchar *)"response.duplicate", ctrType_IntCtr, CTR_FLAG_RESETTABLE,
                                &indexDuplicate));
    STATSCOUNTER_INIT(indexBadArgument, mutIndexBadArgument);
    CHKiRet(statsobj.AddCounter(indexStats, (uchar *)"response.badargument", ctrType_IntCtr, CTR_FLAG_RESETTABLE,
                                &indexBadArgument));
    STATSCOUNTER_INIT(indexBulkRejection, mutIndexBulkRejection);
    CHKiRet(statsobj.AddCounter(indexStats, (uchar *)"response.bulkrejection", ctrType_IntCtr, CTR_FLAG_RESETTABLE,
                                &indexBulkRejection));
    STATSCOUNTER_INIT(indexOtherResponse, mutIndexOtherResponse);
    CHKiRet(statsobj.AddCounter(indexStats, (uchar *)"response.other", ctrType_IntCtr, CTR_FLAG_RESETTABLE,
                                &indexOtherResponse));
    STATSCOUNTER_INIT(rebinds, mutRebinds);
    CHKiRet(statsobj.AddCounter(indexStats, (uchar *)"rebinds", ctrType_IntCtr, CTR_FLAG_RESETTABLE, &rebinds));
    STATSCOUNTER_INIT(indexRequestCount, mutIndexRequestCount);
    CHKiRet(statsobj.AddCounter(indexStats, (uchar *)"requests.count", ctrType_IntCtr, CTR_FLAG_RESETTABLE,
                                &indexRequestCount));
    STATSCOUNTER_INIT(indexRequestTimeMs, mutIndexRequestTimeMs);
    CHKiRet(statsobj.AddCounter(indexStats, (uchar *)"requests.time_ms", ctrType_IntCtr, CTR_FLAG_RESETTABLE,
                                &indexRequestTimeMs));
    STATSCOUNTER_INIT(indexRequestTimeMsMin, mutIndexRequestTimeMsMin);
    CHKiRet(statsobj.AddCounter(indexStats, (uchar *)"requests.time_ms.min", ctrType_IntCtr, CTR_FLAG_RESETTABLE,
                                &indexRequestTimeMsMin));
    STATSCOUNTER_INIT(indexRequestTimeMsMax, mutIndexRequestTimeMsMax);
    CHKiRet(statsobj.AddCounter(indexStats, (uchar *)"requests.time_ms.max", ctrType_IntCtr, CTR_FLAG_RESETTABLE,
                                &indexRequestTimeMsMax));
    CHKiRet(statsobj.ConstructFinalize(indexStats));
    CHKiRet(prop.Construct(&pInputName));
    CHKiRet(prop.SetString(pInputName, UCHAR_CONSTANT("omelasticsearch"), sizeof("omelasticsearch") - 1));
    CHKiRet(prop.ConstructFinalize(pInputName));
ENDmodInit

/* vi:set ai:
 */
