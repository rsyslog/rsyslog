/* SPDX-License-Identifier: Apache-2.0 */
/* imudp.c
 * This is the implementation of the UDP input module.
 *
 * NOTE: read comments in module-template.h to understand how this file
 *       works!
 *
 * Copyright 2007-2026 Rainer Gerhards and Adiscon GmbH.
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
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <limits.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <pthread.h>
#include <signal.h>
#include <poll.h>
#ifdef HAVE_SYS_EPOLL_H
    #include <sys/epoll.h>
#endif
#ifdef HAVE_SCHED_H
    #include <sched.h>
#endif
#ifdef HAVE_SYS_PRCTL_H
    #include <sys/prctl.h>
#endif
#include "rsyslog.h"
#include "dirty.h"
#include "net.h"
#include "cfsysline.h"
#include "module-template.h"
#include "srUtils.h"
#include "errmsg.h"
#include "glbl.h"
#include "msg.h"
#include "parser.h"
#include "datetime.h"
#include "prop.h"
#include "ruleset.h"
#include "statsobj.h"
#include "ratelimit.h"
#include "unicode-helper.h"
#include "imudp_buffer.h"

MODULE_TYPE_INPUT;
MODULE_TYPE_NOKEEP;
MODULE_CNFNAME("imudp")

/* defines */
#define MAX_WRKR_THREADS 32

/* Module static data */
DEF_IMOD_STATIC_DATA;
DEFobjCurrIf(glbl) DEFobjCurrIf(net) DEFobjCurrIf(datetime) DEFobjCurrIf(prop) DEFobjCurrIf(ruleset)
    DEFobjCurrIf(statsobj)


        static struct lstn_s {
    struct lstn_s *next;
    int sock; /* socket */
    ruleset_t *pRuleset; /* bound ruleset */
    prop_t *pInputName;
    statsobj_t *stats; /* listener stats */
    ratelimit_t *ratelimiter;
    struct AllowedSenders *pAllowedSenderRoot;
    sbool bUseLegacyAllowedSender;
    uchar *dfltTZ;
    int max_msg_size; /* per-input datagram size cap, 0 = global maxMessageSize */
    const oversize_opts_t *oversize; /* per-input oversizemsg.* overrides (owned by the instance) */
    STATSCOUNTER_DEF(ctrSubmit, mutCtrSubmit)
    STATSCOUNTER_DEF(ctrDisallowed, mutCtrDisallowed)
} *lcnfRoot = NULL, *lcnfLast = NULL;


static int bLegacyCnfModGlobalsPermitted; /* are legacy module-global config parameters permitted? */
static int bDoACLCheck; /* are ACL checks neeed? Cached once immediately before listener startup */
#define BATCH_SIZE_DFLT 32 /* do not overdo, has heavy toll on memory, especially with large msgs */
#define TIME_REQUERY_DFLT 2
#define SCHED_PRIO_UNSET -12345678 /* a value that indicates that the scheduling priority has not been set */
/* config vars for legacy config system */
static struct configSettings_s {
    uchar *pszBindAddr; /* IP to bind socket to */
    char *pszBindDevice; /* Device to bind socket to */
    uchar *pszSchedPolicy; /* scheduling policy string */
    uchar *pszBindRuleset; /* name of Ruleset to bind to */
    int iSchedPrio; /* scheduling priority */
    int iTimeRequery; /* how often is time to be queried inside tight recv loop? 0=always */
} cs;

#define DFLT_ratelimitInterval 0 /* off by default */
#define DFLT_ratelimitBurst 10000

struct instanceConf_s {
    sbool validated; /* calloc leaves partially parsed instances disabled */
    uchar *pszBindAddr; /* IP to bind socket to */
    char *pszBindDevice; /* Device to bind socket to */
    uchar *pszBindPort; /* Port to bind socket to */
    uchar *pszLstnPortFileName; /* file receiving dynamic port for port="0" */
    uchar *pszBindRuleset; /* name of ruleset to bind to */
    uchar *inputname;
    ruleset_t *pBindRuleset; /* ruleset to bind listener to (use system default if unspecified) */
    uchar *dfltTZ;
    uchar *pszRatelimitName;
    int ratelimitInterval;
    int ratelimitBurst;
    int rcvbuf; /* 0 means: do not set, keep OS default */
    int max_msg_size; /* per-input cap on datagram size, 0 = global maxMessageSize */
    oversize_opts_t oversize; /* per-input oversizemsg.* overrides */
    /* one of the IPFREEBIND_* modes from net.h; values above 1 behave like
     * IPFREEBIND_ENABLED_WITH_LOG */
    int freebind_mode;
    sbool bAddressExclusive;
    struct AllowedSenders *pAllowedSendersRoot;
    struct AllowedSenders *pAllowedSendersLast;
    sbool bAllowedSendersSet;
    struct instanceConf_s *next;
    sbool bAppendPortToInpname;
};

/* The following structure controls the worker threads. Global data is
 * needed for their access.
 */
static struct wrkrInfo_s {
    pthread_t tid; /* the worker's thread ID */
    int id;
    thrdInfo_t *pThrd;
    statsobj_t *stats; /* worker thread stats */
    STATSCOUNTER_DEF(ctrCall_recvmmsg, mutCtrCall_recvmmsg)
    STATSCOUNTER_DEF(ctrCall_recvmsg, mutCtrCall_recvmsg)
    STATSCOUNTER_DEF(ctrMsgsRcvd, mutCtrMsgsRcvd)
    uchar *pRcvBuf; /* receive buffer (for a single packet) */
#ifdef HAVE_RECVMMSG
    struct sockaddr_storage *frominet;
    struct mmsghdr *recvmsg_mmh;
    struct iovec *recvmsg_iov;
#endif
    int started; /* 1 if pthread_create succeeded, 0 otherwise */
} wrkrInfo[MAX_WRKR_THREADS];

struct modConfData_s {
    rsconf_t *pConf; /* our overall config object */
    instanceConf_t *root, *tail;
    uchar *pszSchedPolicy; /* scheduling policy string */
    int iSchedPolicy; /* scheduling policy as SCHED_xxx */
    int iSchedPrio; /* scheduling priority */
    int iTimeRequery; /* how often is time to be queried inside tight recv loop? 0=always */
    int batchSize; /* max nbr of input batch --> also recvmmsg() max count */
    int max_line; /* maximum UDP message size supported */
    size_t rcv_buf_stride;
    size_t rcv_buf_size;
#ifdef HAVE_RECVMMSG
    size_t recvmsg_iov_size;
    size_t recvmsg_mmh_size;
    size_t frominet_size;
#endif
    int8_t wrkrMax; /* max nbr of worker threads */
    sbool configSetViaV2Method;
    sbool bPreserveCase; /* preserves the case of fromhost; "off" by default */
    struct AllowedSenders *pAllowedSendersRoot;
    struct AllowedSenders *pAllowedSendersLast;
    sbool bAllowedSendersSet;
};
static modConfData_t *loadModConf = NULL; /* modConf ptr to use for the current load process */
static modConfData_t *runModConf = NULL; /* modConf ptr to use for the current load process */

/* module-global parameters */
static struct cnfparamdescr modpdescr[] = {{"schedulingpolicy", eCmdHdlrGetWord, 0},
                                           {"schedulingpriority", eCmdHdlrInt, 0},
                                           {"batchsize", eCmdHdlrInt, 0},
                                           {"threads", eCmdHdlrPositiveInt, 0},
                                           {"timerequery", eCmdHdlrNonNegInt, 0},
                                           {"preservecase", eCmdHdlrBinary, 0},
                                           {"allowedsender", eCmdHdlrArray, 0}};
static struct cnfparamblk modpblk = {CNFPARAMBLK_VERSION, sizeof(modpdescr) / sizeof(struct cnfparamdescr), modpdescr};

/* input instance parameters */
static struct cnfparamdescr inppdescr[] = {{"port", eCmdHdlrArray, CNFPARAM_REQUIRED}, /* legacy: InputTCPServerRun */
                                           {"listenportfilename", eCmdHdlrString, 0},
                                           {"defaulttz", eCmdHdlrString, 0},
                                           {"inputname", eCmdHdlrGetWord, 0},
                                           {"inputname.appendport", eCmdHdlrBinary, 0},
                                           {"name", eCmdHdlrGetWord, 0},
                                           {"name.appendport", eCmdHdlrBinary, 0},
                                           {"address", eCmdHdlrString, 0},
                                           {"device", eCmdHdlrString, 0},
                                           {"ratelimit.name", eCmdHdlrString, 0},
                                           {"ratelimit.interval", eCmdHdlrInt, 0},
                                           {"ratelimit.burst", eCmdHdlrInt, 0},
                                           {"rcvbufsize", eCmdHdlrSize, 0},
                                           {"maxmessagesize", eCmdHdlrSize, 0},
                                           {"oversizemsg.errorfile", eCmdHdlrGetWord, 0},
                                           {"oversizemsg.errorfile.rotation.sizelimit", eCmdHdlrSize, 0},
                                           {"oversizemsg.report", eCmdHdlrBinary, 0},
                                           {"oversizemsg.input.mode", eCmdHdlrGetWord, 0},
                                           {"ipfreebind", eCmdHdlrInt, 0},
                                           {"address.exclusive", eCmdHdlrBinary, 0},
                                           {"ruleset", eCmdHdlrString, 0},
                                           {"allowedsender", eCmdHdlrArray, 0}};
static struct cnfparamblk inppblk = {CNFPARAMBLK_VERSION, sizeof(inppdescr) / sizeof(struct cnfparamdescr), inppdescr};

#include "im-helper.h" /* must be included AFTER the type definitions! */


/* Allocate a new listener instance with its defaults and append it to the
 * instance list of the config being loaded. All members not set below are
 * zero/NULL, which is their default.
 */
static rsRetVal ATTR_NONNULL() createInstance(instanceConf_t **const pinst) {
    instanceConf_t *inst;
    DEFiRet;
    CHKmalloc(inst = calloc(1, sizeof(instanceConf_t)));
    inst->ratelimitBurst = -1;
    oversizeOptsInit(&inst->oversize);
    inst->ratelimitInterval = -1;
    inst->freebind_mode = IPFREEBIND_ENABLED_WITH_LOG;
    inst->bAddressExclusive = 0;

    if (loadModConf->tail == NULL) {
        loadModConf->tail = loadModConf->root = inst;
    } else {
        loadModConf->tail->next = inst;
        loadModConf->tail = inst;
    }

    *pinst = inst;
finalize_it:
    RETiRet;
}

/* copy a legacy-config string setting into an instance; an unset or empty
 * setting leaves *pDst NULL.
 */
static rsRetVal dup_legacy_setting(const uchar *const src, uchar **const pDst) {
    DEFiRet;
    *pDst = NULL;
    if (src != NULL && src[0] != '\0') {
        CHKmalloc(*pDst = ustrdup(src));
    }
finalize_it:
    RETiRet;
}

/* This function is called when a new listener instace shall be added to
 * the current config object via the legacy config system. It just shuffles
 * all parameters to the listener in-memory instance.
 * rgerhards, 2011-05-04
 */
static rsRetVal addInstance(void __attribute__((unused)) * pVal, uchar *pNewVal) {
    instanceConf_t *inst;
    uchar *device;
    DEFiRet;

    CHKiRet(createInstance(&inst));
    CHKmalloc(inst->pszBindPort = ustrdup((pNewVal == NULL || *pNewVal == '\0') ? (uchar *)"514" : pNewVal));
    CHKiRet(dup_legacy_setting(cs.pszBindAddr, &inst->pszBindAddr));
    CHKiRet(dup_legacy_setting((uchar *)cs.pszBindDevice, &device));
    inst->pszBindDevice = (char *)device;
    CHKiRet(dup_legacy_setting(cs.pszBindRuleset, &inst->pszBindRuleset));

    inst->validated = 1;
finalize_it:
    free(pNewVal);
    RETiRet;
}

/* free a listener descriptor that was never linked into lcnfRoot */
static void discard_unlinked_listener(struct lstn_s *const lstn) {
    if (lstn == NULL) {
        return;
    }
    if (lstn->ratelimiter != NULL) {
        ratelimitDestruct(lstn->ratelimiter);
    }
    if (lstn->pInputName != NULL) {
        prop.Destruct(&lstn->pInputName);
    }
    if (lstn->stats != NULL) {
        statsobj.Destruct(&lstn->stats);
    }
    free(lstn);
}

/* close socks[first..socks[0]]; socks[0] holds the number of sockets */
static void ATTR_NONNULL() close_sockets_from(const int *const socks, int first) {
    while (first <= socks[0]) {
        close(socks[first++]);
    }
}

static rsRetVal writeListenPortFile(const uchar *const pszLstnPortFileName, const unsigned listenPort) {
    char portBuf[32];
    const char *const path = (const char *)pszLstnPortFileName;
    struct stat st;
    ssize_t len;
    ssize_t done = 0;
    int fd = -1;
    DEFiRet;

    const int lstatRet = lstat(path, &st);
    if (lstatRet == 0 && !S_ISREG(st.st_mode)) {
        LogError(0, RS_RET_IO_ERROR,
                 "imudp: listenPortFileName: "
                 "refusing to write to non-regular file");
        ABORT_FINALIZE(RS_RET_IO_ERROR);
    } else if (lstatRet != 0 && errno != ENOENT) {
        LogError(errno, RS_RET_IO_ERROR,
                 "imudp: listenPortFileName: "
                 "error while trying to inspect file");
        ABORT_FINALIZE(RS_RET_IO_ERROR);
    }

    fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK, S_IRUSR | S_IWUSR);
    if (fd == -1) {
        LogError(errno, RS_RET_IO_ERROR,
                 "imudp: listenPortFileName: "
                 "error while trying to open file");
        ABORT_FINALIZE(RS_RET_IO_ERROR);
    }
    if (fstat(fd, &st) != 0) {
        LogError(errno, RS_RET_IO_ERROR,
                 "imudp: listenPortFileName: "
                 "error while trying to inspect open file");
        ABORT_FINALIZE(RS_RET_IO_ERROR);
    }
    if (!S_ISREG(st.st_mode)) {
        LogError(0, RS_RET_IO_ERROR,
                 "imudp: listenPortFileName: "
                 "refusing to write to non-regular file");
        ABORT_FINALIZE(RS_RET_IO_ERROR);
    }

    len = snprintf(portBuf, sizeof(portBuf), "%u", listenPort);
    portBuf[sizeof(portBuf) - 1] = '\0';
    if (len < 0 || len >= (ssize_t)sizeof(portBuf)) {
        LogError(0, RS_RET_IO_ERROR,
                 "imudp: listenPortFileName: "
                 "port string truncated or encoding error");
        ABORT_FINALIZE(RS_RET_IO_ERROR);
    }
    while (done < len) {
        const ssize_t written = write(fd, portBuf + done, (size_t)(len - done));
        if (written < 0) {
            if (errno == EINTR) continue;
            LogError(errno, RS_RET_IO_ERROR,
                     "imudp: listenPortFileName: "
                     "error while trying to write file");
            ABORT_FINALIZE(RS_RET_IO_ERROR);
        } else if (written == 0) {
            LogError(0, RS_RET_IO_ERROR,
                     "imudp: listenPortFileName: "
                     "error while trying to write file");
            ABORT_FINALIZE(RS_RET_IO_ERROR);
        }
        done += written;
    }
    if (close(fd) != 0) {
        fd = -1;
        LogError(errno, RS_RET_IO_ERROR,
                 "imudp: listenPortFileName: "
                 "error while trying to close file");
        ABORT_FINALIZE(RS_RET_IO_ERROR);
    }
    fd = -1;

finalize_it:
    if (fd != -1) close(fd);
    RETiRet;
}


/* This function is called when a new listener shall be added. It takes
 * the instance config description, tries to bind the socket and, if that
 * succeeds, adds it to the list of existing listen sockets.
 */
static rsRetVal addListner(instanceConf_t *inst) {
    DEFiRet;
    uchar *bindAddr;
    int *newSocks = NULL;
    int iSrc = 1;
    struct lstn_s *newlcnfinfo = NULL;
    uchar *bindName;
    uchar *port;
    uchar dispname[64], inpnameBuf[128];
    uchar *inputname;

    if (!inst->validated) return RS_RET_INVALID_PARAMS;
    /* check which address to bind to. We could do this more compact, but have not
     * done so in order to make the code more readable. -- rgerhards, 2007-12-27
     */
    if (inst->pszBindAddr == NULL)
        bindAddr = NULL;
    else if (inst->pszBindAddr[0] == '*' && inst->pszBindAddr[1] == '\0')
        bindAddr = NULL;
    else
        bindAddr = inst->pszBindAddr;
    bindName = (bindAddr == NULL) ? (uchar *)"*" : bindAddr;
    port = (inst->pszBindPort == NULL || *inst->pszBindPort == '\0') ? (uchar *)"514" : inst->pszBindPort;

    DBGPRINTF("Trying to open syslog UDP ports at %s:%s.\n", bindName, inst->pszBindPort);

    if (inst->max_msg_size > glbl.GetMaxLine(runModConf->pConf)) {
        LogMsg(0, RS_RET_OK, LOG_WARNING,
               "imudp: input maxMessageSize %d exceeds global maxMessageSize %d - the global limit is used",
               inst->max_msg_size, glbl.GetMaxLine(runModConf->pConf));
    }
    newSocks =
        net.create_udp_socket(bindAddr, port, inst->bAddressExclusive ? NET_UDP_SERVER_EXCLUSIVE : NET_UDP_SERVER,
                              inst->rcvbuf, 0, inst->freebind_mode, inst->pszBindDevice);
    if (newSocks != NULL) {
        if (inst->pszLstnPortFileName != NULL && newSocks[0] != 1) {
            LogError(0, RS_RET_INVALID_PARAMS,
                     "imudp: listenPortFileName requires exactly one bound "
                     "socket, got %d; set address to a single local address",
                     newSocks[0]);
            ABORT_FINALIZE(RS_RET_INVALID_PARAMS);
        }
        /* we now need to add the new sockets to the existing set */
        /* ready to copy */
        for (iSrc = 1; iSrc <= newSocks[0]; ++iSrc) {
            union {
                struct sockaddr_storage storage;
                struct sockaddr_in ipv4;
                struct sockaddr_in6 ipv6;
            } sa;
            socklen_t salen = sizeof(sa.storage);
            const char *suffix;
            unsigned listenPort = 0;
            CHKmalloc(newlcnfinfo = (struct lstn_s *)calloc(1, sizeof(struct lstn_s)));
            newlcnfinfo->sock = newSocks[iSrc];
            newlcnfinfo->pRuleset = inst->pBindRuleset;
            newlcnfinfo->dfltTZ = inst->dfltTZ;
            newlcnfinfo->max_msg_size = inst->max_msg_size;
            newlcnfinfo->oversize = &inst->oversize;
            if (inst->bAllowedSendersSet) {
                newlcnfinfo->pAllowedSenderRoot = inst->pAllowedSendersRoot;
                newlcnfinfo->bUseLegacyAllowedSender = 0;
            } else if (runModConf->bAllowedSendersSet) {
                newlcnfinfo->pAllowedSenderRoot = runModConf->pAllowedSendersRoot;
                newlcnfinfo->bUseLegacyAllowedSender = 0;
            } else {
                newlcnfinfo->pAllowedSenderRoot = NULL;
                newlcnfinfo->bUseLegacyAllowedSender = 1;
            }
            /* query socket IPv4 vs IPv6 */
            sa.storage.ss_family = 0; /* just to keep CLANG static analyzer happy! */
            if (getsockname(newlcnfinfo->sock, (struct sockaddr *)&sa.storage, &salen) != 0) {
                suffix = "error_getting_AF...";
            } else {
                if (sa.storage.ss_family == AF_INET) {
                    suffix = "IPv4";
                    listenPort = ntohs(sa.ipv4.sin_port);
                } else if (sa.storage.ss_family == AF_INET6) {
                    suffix = "IPv6";
                    listenPort = ntohs(sa.ipv6.sin6_port);
                } else {
                    suffix = "AF_unknown";
                }
            }
            if (inst->inputname == NULL) {
                inputname = (uchar *)"imudp";
            } else {
                inputname = inst->inputname;
            }
            snprintf((char *)dispname, sizeof(dispname), "%s(%s/%s/%s)", inputname, bindName, port, suffix);
            dispname[sizeof(dispname) - 1] = '\0'; /* just to be on the save side... */
            if (inst->pszRatelimitName != NULL) {
                CHKiRet(ratelimitNewFromConfig(&newlcnfinfo->ratelimiter, runModConf->pConf,
                                               (char *)inst->pszRatelimitName, (char *)dispname, NULL));
                /* named ratelimiters use the shared registry configuration exclusively.
                 * Per-instance interval/burst parameters are ignored/prohibited when ratelimit.name is set.
                 */
            } else {
                CHKiRet(ratelimitNew(&newlcnfinfo->ratelimiter, (char *)dispname, NULL));
                ratelimitSetLinuxLike(newlcnfinfo->ratelimiter,
                                      (inst->ratelimitInterval == -1) ? 0 : (unsigned)inst->ratelimitInterval,
                                      (inst->ratelimitBurst == -1) ? 0 : (unsigned)inst->ratelimitBurst);
            }
            ratelimitSetThreadSafe(newlcnfinfo->ratelimiter);
            if (inst->bAppendPortToInpname) {
                snprintf((char *)inpnameBuf, sizeof(inpnameBuf), "%s%s", inputname, port);
                inpnameBuf[sizeof(inpnameBuf) - 1] = '\0';
                inputname = inpnameBuf;
            }
            CHKiRet(prop.Construct(&newlcnfinfo->pInputName));
            CHKiRet(prop.SetString(newlcnfinfo->pInputName, inputname, ustrlen(inputname)));
            CHKiRet(prop.ConstructFinalize(newlcnfinfo->pInputName));
            /* support statistics gathering */
            CHKiRet(statsobj.Construct(&(newlcnfinfo->stats)));
            CHKiRet(statsobj.SetName(newlcnfinfo->stats, dispname));
            CHKiRet(statsobj.SetOrigin(newlcnfinfo->stats, (uchar *)"imudp"));
            STATSCOUNTER_INIT(newlcnfinfo->ctrSubmit, newlcnfinfo->mutCtrSubmit);
            CHKiRet(statsobj.AddCounter(newlcnfinfo->stats, UCHAR_CONSTANT("submitted"), ctrType_IntCtr,
                                        CTR_FLAG_RESETTABLE, &(newlcnfinfo->ctrSubmit)));
            STATSCOUNTER_INIT(newlcnfinfo->ctrDisallowed, newlcnfinfo->mutCtrDisallowed);
            CHKiRet(statsobj.AddCounter(newlcnfinfo->stats, UCHAR_CONSTANT("disallowed"), ctrType_IntCtr,
                                        CTR_FLAG_RESETTABLE, &(newlcnfinfo->ctrDisallowed)));
            CHKiRet(statsobj.ConstructFinalize(newlcnfinfo->stats));
            if (inst->pszLstnPortFileName != NULL) {
                if (listenPort == 0) {
                    LogError(0, RS_RET_IO_ERROR,
                             "imudp: listenPortFileName: "
                             "could not determine bound UDP port");
                    ABORT_FINALIZE(RS_RET_IO_ERROR);
                }
                CHKiRet(writeListenPortFile(inst->pszLstnPortFileName, listenPort));
            }
            /* link to list. Order must be preserved to take care for
             * conflicting matches.
             */
            if (lcnfRoot == NULL) lcnfRoot = newlcnfinfo;
            if (lcnfLast == NULL)
                lcnfLast = newlcnfinfo;
            else {
                lcnfLast->next = newlcnfinfo;
                lcnfLast = newlcnfinfo;
            }
            newlcnfinfo = NULL; /* now owned by the listener list */
        }
    } else {
        LogError(0, NO_ERRCODE,
                 "imudp: Could not create udp listener,"
                 " %s port %s bind-address %s.",
                 runConf->globals.bRequireAllInputs ? "failing startup for" : "ignoring", port, bindAddr);
        if (runConf->globals.bRequireAllInputs) iRet = RS_RET_COULD_NOT_BIND;
    }

finalize_it:
    if (iRet != RS_RET_OK) {
        /* the listener being set up when the error hit is not yet linked
         * into the list; it owns newSocks[iSrc], all later sockets are
         * unowned. Release all of them.
         */
        discard_unlinked_listener(newlcnfinfo);
        if (newSocks != NULL) {
            close_sockets_from(newSocks, iSrc);
        }
    }

    free(newSocks);
    RETiRet;
}

static void discard_udp_listeners(void) {
    struct lstn_s *lstn = lcnfRoot;
    while (lstn != NULL) {
        struct lstn_s *next = lstn->next;
        statsobj.Destruct(&lstn->stats);
        ratelimitDestruct(lstn->ratelimiter);
        close(lstn->sock);
        prop.Destruct(&lstn->pInputName);
        free(lstn);
        lstn = next;
    }
    lcnfRoot = lcnfLast = NULL;
}


static inline void std_checkRuleset_genErrMsg(__attribute__((unused)) modConfData_t *modConf, instanceConf_t *inst) {
    LogError(0, NO_ERRCODE,
             "imudp: ruleset '%s' for %s:%s not found - "
             "using default ruleset instead",
             inst->pszBindRuleset, inst->pszBindAddr == NULL ? "*" : (char *)inst->pszBindAddr, inst->pszBindPort);
}


#ifdef HAVE_RECVMMSG
static rsRetVal validate_batch_size(const long long value) {
    if (value < 1 || value > INT_MAX) {
        LogError(0, RS_RET_PARAM_ERROR,
                 "imudp: invalid value for 'BatchSize' parameter given is %lld, valid range is 1..%d", value, INT_MAX);
        return RS_RET_PARAM_ERROR;
    }

    return RS_RET_OK;
}
#endif


static rsRetVal compute_receive_buffer_sizes(modConfData_t *const modConf) {
    size_t batch_size = 1;

    modConf->max_line = glbl.GetMaxLine(modConf->pConf);
#ifdef HAVE_RECVMMSG
    batch_size = (size_t)modConf->batchSize;
#endif
    if (!imudp_compute_buffer_layout((size_t)modConf->max_line, batch_size, &modConf->rcv_buf_stride,
                                     &modConf->rcv_buf_size)) {
        LogError(0, RS_RET_PARAM_ERROR,
                 "imudp: maxMessageSize (%d) and BatchSize (%zu) exceed the addressable receive buffer size",
                 modConf->max_line, batch_size);
        return RS_RET_PARAM_ERROR;
    }

#ifdef HAVE_RECVMMSG
    if (!imudp_checked_size_mul(batch_size, sizeof(struct iovec), &modConf->recvmsg_iov_size) ||
        !imudp_checked_size_mul(batch_size, sizeof(struct mmsghdr), &modConf->recvmsg_mmh_size) ||
        !imudp_checked_size_mul(batch_size, sizeof(struct sockaddr_storage), &modConf->frominet_size)) {
        LogError(0, RS_RET_PARAM_ERROR, "imudp: BatchSize (%zu) exceeds the addressable receive metadata size",
                 batch_size);
        return RS_RET_PARAM_ERROR;
    }
#endif

    return RS_RET_OK;
}


/* Final sender check for an allowed sender list (legacy global or
 * listener-specific) that contains hostname entries the sender's IP did not
 * already match. The sender is resolved via the DNS cache. Returns 1 if
 * permitted and 0 otherwise; if the sender cannot be resolved, it is not
 * permitted. Called for every message that needs it; the cost is bounded by
 * the DNS cache.
 */
static int isAllowedSenderByName(struct lstn_s *const lstn, struct sockaddr_storage *const frominet) {
    prop_t *localName = NULL;
    prop_t *fqdn = NULL;
    prop_t *ip = NULL;
    int bIsPermitted = 0;

    if (net.cvthname(frominet, &localName, &fqdn, &ip) == RS_RET_OK) {
        if (lstn->bUseLegacyAllowedSender) {
            bIsPermitted =
                net.isAllowedSender2((uchar *)"UDP", (struct sockaddr *)frominet, (char *)propGetSzStr(fqdn), 1) == 1;
        } else {
            bIsPermitted = net.isAllowedSenderList(lstn->pAllowedSenderRoot, (struct sockaddr *)frominet,
                                                   (char *)propGetSzStr(fqdn), 1) == 1;
        }
        DBGPRINTF("imudp: hostname-based ACL check for '%s': %s\n", propGetSzStr(fqdn),
                  bIsPermitted ? "permitted" : "not permitted");
    } else {
        DBGPRINTF("imudp: sender could not be resolved, hostname-based ACL check fails\n");
    }
    /* cvthname() hands out references even on failure */
    if (localName != NULL) prop.Destruct(&localName);
    if (fqdn != NULL) prop.Destruct(&fqdn);
    if (ip != NULL) prop.Destruct(&ip);
    return bIsPermitted;
}


/* Effective receive size for a listener: the per-input maxMessageSize may only lower the
 * global limit, which also bounds the worker receive buffers.
 */
static size_t imudp_lstn_max_line(const struct lstn_s *const lstn) {
    size_t lim = (size_t)runModConf->max_line;
    if (lstn->max_msg_size > 0 && (size_t)lstn->max_msg_size < lim) lim = (size_t)lstn->max_msg_size;
    return lim;
}

/* This function processes received data. It provides unified handling
 * in cases where recvmmsg() is available and not.
 */
static rsRetVal processPacket(struct lstn_s *lstn,
                              struct sockaddr_storage *frominetPrev,
                              struct lstn_s **ppLstnPrev,
                              int *pbIsPermitted,
                              uchar *rcvBuf,
                              ssize_t lenRcvBuf,
                              struct syslogTime *stTime,
                              time_t ttGenTime,
                              struct sockaddr_storage *frominet,
                              socklen_t socklen,
                              const int bTruncated,
                              multi_submit_t *multiSub) {
    DEFiRet;
    smsg_t *pMsg = NULL;
    int bIsPermitted;

    if (lenRcvBuf == 0) FINALIZE; /* this looks a bit strange, but practice shows it happens... */

    /* if we reach this point, we had a good receive and can process the packet received */
    /* check if we have a different sender than before, if so, we need to query some new values */
    if (bDoACLCheck) {
        const socklen_t cmpSocklen = sizeof(struct sockaddr_storage);
        int bNewSender = 0;
        if (*ppLstnPrev != lstn || net.CmpHost(frominet, frominetPrev, cmpSocklen) != 0) {
            memcpy(frominetPrev, frominet, cmpSocklen); /* update cache indicator */
            *ppLstnPrev = lstn;
            bNewSender = 1;
            /* Here we check if a host is permitted to send us syslog messages. If it isn't,
             * we do not further process the message but log a warning (if we are
             * configured to do this). Only the result of the IP-based check is
             * cached for subsequent messages from the same sender and listener.
             */
            if (lstn->bUseLegacyAllowedSender) {
                *pbIsPermitted = net.isAllowedSender2((uchar *)"UDP", (struct sockaddr *)frominet, "", 0);
            } else {
                *pbIsPermitted = net.isAllowedSenderList(lstn->pAllowedSenderRoot, (struct sockaddr *)frominet, "", 0);
            }
        }
        /* If hostname entries remain to be checked (result 2), the final
         * decision is taken for every message. The name comes from the DNS
         * cache, so this is cheap, and a decision based on a name follows the
         * cache's entry expiry instead of being kept for as long as the same
         * sender keeps sending (e.g. after a temporary resolution failure).
         */
        bIsPermitted = *pbIsPermitted;
        if (bIsPermitted == 2) {
            bIsPermitted = isAllowedSenderByName(lstn, frominet);
        }

        if (bIsPermitted == 0 && bNewSender) {
            DBGPRINTF("msg is not from an allowed sender\n");
            STATSCOUNTER_INC(lstn->ctrDisallowed, lstn->mutCtrDisallowed);
            if (glbl.GetOptionDisallowWarning(runModConf->pConf)) {
                LogError(0, NO_ERRCODE, "imudp: UDP message from disallowed sender discarded");
            }
        }
    } else {
        *pbIsPermitted = 1; /* no check -> everything permitted */
        bIsPermitted = 1;
    }

    DBGPRINTF("recv(%d,%d),acl:%d,msg:%.*s\n", lstn->sock, (int)lenRcvBuf, bIsPermitted, (int)lenRcvBuf, rcvBuf);

    if (bIsPermitted == 1) {
        /* we now create our own message object and submit it to the queue */
        CHKiRet(msgConstructWithTime(&pMsg, stTime, ttGenTime));
        MsgSetRawMsg(pMsg, (char *)rcvBuf, lenRcvBuf);
        MsgSetInputName(pMsg, lstn->pInputName);
        MsgSetRuleset(pMsg, lstn->pRuleset);
        MsgSetFlowControlType(pMsg, eFLOWCTL_NO_DELAY);
        if (lstn->dfltTZ != NULL) MsgSetDfltTZ(pMsg, (char *)lstn->dfltTZ);
        /* the sender ACL is fully decided above; preservecase keeps
         * fromhost exactly as resolved.
         */
        pMsg->msgFlags =
            NEEDS_PARSING | PARSE_HOSTNAME | NEEDS_DNSRESOL | (runModConf->bPreserveCase ? PRESERVE_CASE : 0);
        CHKiRet(msgSetFromSockinfoLen(pMsg, frominet, socklen));
        /* The kernel cut the datagram at the receive length. This is only reported for inputs
         * with a per-input size cap or oversizemsg.* override, so global behaviour is unchanged. */
        if (bTruncated && (lstn->max_msg_size > 0 || oversizeOptsActive(lstn->oversize))) {
            if (oversizeOptsReport(lstn->oversize, glblReportOversizeMessage(runModConf->pConf))) {
                LogMsg(0, RS_RET_OVERSIZE_MSG, LOG_WARNING,
                       "imudp: received oversize datagram, max msg size is %zu bytes, truncating",
                       imudp_lstn_max_line(lstn));
            }
            writeOversizeMessageLogOpts(lstn->oversize, pMsg);
        }
        CHKiRet(ratelimitAddMsg(lstn->ratelimiter, multiSub, pMsg));
        STATSCOUNTER_INC(lstn->ctrSubmit, lstn->mutCtrSubmit);
    }

finalize_it:
    /* RS_RET_DISCARDMSG comes from the rate limiter, which then owns pMsg */
    if (iRet != RS_RET_OK && iRet != RS_RET_DISCARDMSG && pMsg != NULL) {
        msgDestruct(&pMsg);
    }
    RETiRet;
}


/* The following "two" functions are helpers to runInput. Actually, it is
 * just one function. Depending on whether or not we have recvmmsg(),
 * an appropriate version is compiled (as such we need to maintain both!).
 */
#ifdef HAVE_RECVMMSG
static rsRetVal processSocket(struct wrkrInfo_s *pWrkr,
                              struct lstn_s *lstn,
                              struct sockaddr_storage *frominetPrev,
                              struct lstn_s **ppLstnPrev,
                              int *pbIsPermitted) {
    DEFiRet;
    int iNbrTimeUsed;
    time_t ttGenTime = 0; /* to avoid clang static analyzer false positive */
    /* note: we do never use this time, because we always get a
     * requery below on first loop iteration */
    struct syslogTime stTime;
    char errStr[1024];
    smsg_t *pMsgs[CONF_NUM_MULTISUB];
    multi_submit_t multiSub;
    int nelem;
    int i;

    multiSub.ppMsgs = pMsgs;
    multiSub.maxElem = CONF_NUM_MULTISUB;
    multiSub.nElem = 0;
    iNbrTimeUsed = 0;
    while (1) { /* loop is terminated if we have a "bad" receive, done below in the body */
        if (thrdGetShallStop(pWrkr->pThrd) == RSTRUE) ABORT_FINALIZE(RS_RET_FORCE_TERM);
        memset(pWrkr->recvmsg_iov, 0, runModConf->recvmsg_iov_size);
        memset(pWrkr->recvmsg_mmh, 0, runModConf->recvmsg_mmh_size);
        memset(pWrkr->frominet, 0, runModConf->frominet_size);
        for (i = 0; i < runModConf->batchSize; ++i) {
            const size_t offset = (size_t)i * runModConf->rcv_buf_stride;
            pWrkr->recvmsg_iov[i].iov_base = pWrkr->pRcvBuf + offset;
            pWrkr->recvmsg_iov[i].iov_len = imudp_lstn_max_line(lstn);
            pWrkr->recvmsg_mmh[i].msg_hdr.msg_namelen = sizeof(struct sockaddr_storage);
            pWrkr->recvmsg_mmh[i].msg_hdr.msg_name = &(pWrkr->frominet[i]);
            pWrkr->recvmsg_mmh[i].msg_hdr.msg_iov = &(pWrkr->recvmsg_iov[i]);
            pWrkr->recvmsg_mmh[i].msg_hdr.msg_iovlen = 1;
        }
        nelem = recvmmsg(lstn->sock, pWrkr->recvmsg_mmh, (unsigned int)runModConf->batchSize, 0, NULL);
        STATSCOUNTER_INC(pWrkr->ctrCall_recvmmsg, pWrkr->mutCtrCall_recvmmsg);
        DBGPRINTF("imudp: recvmmsg returned %d (errno %d)\n", nelem, errno);
        if (nelem < 0 && errno == ENOSYS) {
            /* be careful: some versions of valgrind do not support recvmmsg()! */
            DBGPRINTF("imudp: error ENOSYS on call to recvmmsg() - fall back to recvmsg\n");
            nelem = recvmsg(lstn->sock, &(pWrkr->recvmsg_mmh[0].msg_hdr), 0);
            STATSCOUNTER_INC(pWrkr->ctrCall_recvmsg, pWrkr->mutCtrCall_recvmsg);
            if (nelem >= 0) {
                pWrkr->recvmsg_mmh[0].msg_len = nelem;
                nelem = 1;
            }
        }
        if (nelem < 0) {
            if (errno != EINTR && errno != EAGAIN) {
                rs_strerror_r(errno, errStr, sizeof(errStr));
                DBGPRINTF("INET socket error: %d = %s.\n", errno, errStr);
                LogError(errno, NO_ERRCODE, "imudp: error receiving on socket: %s", errStr);
            }
            ABORT_FINALIZE(RS_RET_ERR);
            // this most often is NOT an error, state is not checked by caller!
        }

        if ((runModConf->iTimeRequery == 0) || (iNbrTimeUsed++ % runModConf->iTimeRequery) == 0) {
            datetime.getCurrTime(&stTime, &ttGenTime, TIME_IN_LOCALTIME);
        }

        pWrkr->ctrMsgsRcvd += nelem;
        for (i = 0; i < nelem; ++i) {
            processPacket(lstn, frominetPrev, ppLstnPrev, pbIsPermitted,
                          pWrkr->recvmsg_mmh[i].msg_hdr.msg_iov->iov_base, pWrkr->recvmsg_mmh[i].msg_len, &stTime,
                          ttGenTime, &(pWrkr->frominet[i]), pWrkr->recvmsg_mmh[i].msg_hdr.msg_namelen,
                          (pWrkr->recvmsg_mmh[i].msg_hdr.msg_flags & MSG_TRUNC) != 0, &multiSub);
        }
    }

finalize_it:
    multiSubmitFlush(&multiSub);
    RETiRet;
}
#else /* we do not have recvmmsg() */
/* This function is a helper to runInput. I have extracted it
 * from the main loop just so that we do not have that large amount of code
 * in a single place. This function takes a socket and pulls messages from
 * it until the socket does not have any more waiting.
 * rgerhards, 2008-01-08
 * We try to read from the file descriptor until there
 * is no more data. This is done in the hope to get better performance
 * out of the system. However, this also means that a descriptor
 * monopolizes processing while it contains data. This can lead to
 * data loss in other descriptors. However, if the system is incapable of
 * handling the workload, we will loss data in any case. So it doesn't really
 * matter where the actual loss occurs - it is always random, because we depend
 * on scheduling order. -- rgerhards, 2008-10-02
 */
static rsRetVal processSocket(struct wrkrInfo_s *pWrkr,
                              struct lstn_s *lstn,
                              struct sockaddr_storage *frominetPrev,
                              struct lstn_s **ppLstnPrev,
                              int *pbIsPermitted) {
    int iNbrTimeUsed;
    time_t ttGenTime;
    struct syslogTime stTime;
    ssize_t lenRcvBuf;
    struct sockaddr_storage frominet;
    multi_submit_t multiSub;
    smsg_t *pMsgs[CONF_NUM_MULTISUB];
    char errStr[1024];
    struct msghdr mh;
    struct iovec iov[1];
    DEFiRet;

    multiSub.ppMsgs = pMsgs;
    multiSub.maxElem = CONF_NUM_MULTISUB;
    multiSub.nElem = 0;
    iNbrTimeUsed = 0;
    while (1) { /* loop is terminated if we have a bad receive, done below in the body */
        if (thrdGetShallStop(pWrkr->pThrd) == RSTRUE) ABORT_FINALIZE(RS_RET_FORCE_TERM);
        memset(&frominet, 0, sizeof(frominet));
        memset(iov, 0, sizeof(iov));
        iov[0].iov_base = pWrkr->pRcvBuf;
        iov[0].iov_len = imudp_lstn_max_line(lstn);
        memset(&mh, 0, sizeof(mh));
        mh.msg_name = &frominet;
        mh.msg_namelen = sizeof(struct sockaddr_storage);
        mh.msg_iov = iov;
        mh.msg_iovlen = 1;
        lenRcvBuf = recvmsg(lstn->sock, &mh, 0);
        STATSCOUNTER_INC(pWrkr->ctrCall_recvmsg, pWrkr->mutCtrCall_recvmsg);
        if (lenRcvBuf < 0) {
            if (errno != EINTR && errno != EAGAIN) {
                rs_strerror_r(errno, errStr, sizeof(errStr));
                DBGPRINTF("INET socket error: %d = %s.\n", errno, errStr);
                LogError(errno, NO_ERRCODE, "imudp: error receiving on socket: %s", errStr);
            }
            ABORT_FINALIZE(RS_RET_ERR);
            // this most often is NOT an error, state is not checked by caller!
        }

        ++pWrkr->ctrMsgsRcvd;
        if ((runModConf->iTimeRequery == 0) || (iNbrTimeUsed++ % runModConf->iTimeRequery) == 0) {
            datetime.getCurrTime(&stTime, &ttGenTime, TIME_IN_LOCALTIME);
        }

        CHKiRet(processPacket(lstn, frominetPrev, ppLstnPrev, pbIsPermitted, pWrkr->pRcvBuf, lenRcvBuf, &stTime,
                              ttGenTime, &frominet, mh.msg_namelen, (mh.msg_flags & MSG_TRUNC) != 0, &multiSub));
    }


finalize_it:
    multiSubmitFlush(&multiSub);
    RETiRet;
}
#endif /* #ifdef HAVE_RECVMMSG */


/* Optional real-time scheduling of the imudp worker threads.
 *
 * The policy is given by name; only policies the platform defines are
 * accepted. Validation happens once at config check time: if anything is
 * wrong the settings are dropped (iSchedPrio = SCHED_PRIO_UNSET), an
 * error is logged and imudp runs with default scheduling. Applying the
 * validated settings later can therefore not fail on bad input.
 */
#ifdef HAVE_PTHREAD_SETSCHEDPARAM
static const struct {
    const char *name;
    int policy;
} sched_policies[] = {
    #ifdef SCHED_FIFO
    {"fifo", SCHED_FIFO},
    #endif
    #ifdef SCHED_RR
    {"rr", SCHED_RR},
    #endif
    #ifdef SCHED_OTHER
    {"other", SCHED_OTHER},
    #endif
    {NULL, 0}};

/* map the configured policy name to its SCHED_xxx value; returns 0 if unknown */
static int ATTR_NONNULL() lookup_sched_policy(const char *const name, int *const pPolicy) {
    for (int i = 0; sched_policies[i].name != NULL; ++i) {
        if (!strcasecmp(name, sched_policies[i].name)) {
            *pPolicy = sched_policies[i].policy;
            return 1;
        }
    }
    return 0;
}
#endif /* #ifdef HAVE_PTHREAD_SETSCHEDPARAM */

/* validate the scheduling settings of modConf; on any problem they are
 * disabled and the reason is logged. Never returns a fatal error.
 */
static rsRetVal ATTR_NONNULL() checkSchedParam(modConfData_t *const modConf) {
    const int havePolicy = (modConf->pszSchedPolicy != NULL);
    const int havePrio = (modConf->iSchedPrio != SCHED_PRIO_UNSET);
    DEFiRet;

    if (!havePolicy && !havePrio) {
        FINALIZE; /* feature not used */
    }
    if (!havePolicy || !havePrio) {
        LogError(0, RS_RET_ERR_SCHED_PARAMS, "imudp: scheduling %s set, but without %s - ignoring settings",
                 havePolicy ? "policy" : "priority", havePolicy ? "priority" : "policy");
        ABORT_FINALIZE(RS_RET_ERR_SCHED_PARAMS);
    }
#ifdef HAVE_PTHREAD_SETSCHEDPARAM
    if (!lookup_sched_policy((const char *)modConf->pszSchedPolicy, &modConf->iSchedPolicy)) {
        LogError(0, RS_RET_ERR_SCHED_PARAMS, "imudp: invalid scheduling policy '%s' - ignoring settings",
                 modConf->pszSchedPolicy);
        ABORT_FINALIZE(RS_RET_ERR_SCHED_PARAMS);
    }
    #ifdef HAVE_SCHED_GET_PRIORITY_MAX
    {
        const int prioMin = sched_get_priority_min(modConf->iSchedPolicy);
        const int prioMax = sched_get_priority_max(modConf->iSchedPolicy);
        if (modConf->iSchedPrio < prioMin || modConf->iSchedPrio > prioMax) {
            LogError(0, RS_RET_ERR_SCHED_PARAMS,
                     "imudp: scheduling priority %d is outside the range %d..%d "
                     "allowed for policy '%s' - ignoring settings",
                     modConf->iSchedPrio, prioMin, prioMax, modConf->pszSchedPolicy);
            ABORT_FINALIZE(RS_RET_ERR_SCHED_PARAMS);
        }
    }
    #endif
#else
    LogError(0, RS_RET_ERR_SCHED_PARAMS,
             "imudp: scheduling settings given, but pthread_setschedparam() "
             "is not available on this platform - ignoring settings");
    ABORT_FINALIZE(RS_RET_ERR_SCHED_PARAMS);
#endif

finalize_it:
    if (iRet != RS_RET_OK) {
        modConf->iSchedPrio = SCHED_PRIO_UNSET; /* nothing will be applied */
    }
    RETiRet;
}

/* apply the scheduling settings validated by checkSchedParam() to the
 * calling thread; failure is logged but not fatal.
 */
static void ATTR_NONNULL() setSchedParams(modConfData_t *const modConf) {
#ifdef HAVE_PTHREAD_SETSCHEDPARAM
    if (modConf->iSchedPrio == SCHED_PRIO_UNSET) {
        return;
    }
    struct sched_param param;
    memset(&param, 0, sizeof(param));
    param.sched_priority = modConf->iSchedPrio;
    DBGPRINTF("imudp: setting scheduling policy '%s', priority %d\n", modConf->pszSchedPolicy, modConf->iSchedPrio);
    const int err = pthread_setschedparam(pthread_self(), modConf->iSchedPolicy, &param);
    if (err != 0) {
        LogError(err, RS_RET_ERR_SCHED_PARAMS,
                 "imudp: pthread_setschedparam() failed - continuing with default scheduling");
    }
#else
    (void)modConf;
#endif
}


/* This function implements the main reception loop. Depending on the environment,
 * we either use the traditional (but slower) select() or the Linux-specific epoll()
 * interface. ./configure settings control which one is used.
 * rgerhards, 2009-09-09
 */
#if defined(HAVE_EPOLL_CREATE1) || defined(HAVE_EPOLL_CREATE)
    #define NUM_EPOLL_EVENTS 10
/* create the epoll instance for the worker, close-on-exec where possible.
 * epoll_create1() is preferred; kernels that lack it (ENOSYS) get the
 * classic epoll_create() and FD_CLOEXEC is set afterwards.
 * Returns the fd or -1 (errno set).
 */
static int create_epoll_fd(void) {
    #if defined(EPOLL_CLOEXEC) && defined(HAVE_EPOLL_CREATE1)
    const int fd1 = epoll_create1(EPOLL_CLOEXEC);
    if (fd1 >= 0 || errno != ENOSYS) {
        return fd1;
    }
    #endif
    const int fd = epoll_create(NUM_EPOLL_EVENTS);
    if (fd >= 0) {
        (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
    }
    return fd;
}

static rsRetVal rcvMainLoop(struct wrkrInfo_s *const __restrict__ pWrkr) {
    DEFiRet;
    int nfds;
    int efd = -1;
    int i;
    struct sockaddr_storage frominetPrev;
    struct lstn_s *lstnPrev;
    int bIsPermitted;
    struct epoll_event *udpEPollEvt = NULL;
    struct epoll_event currEvt[NUM_EPOLL_EVENTS];
    char errStr[1024];
    struct lstn_s *lstn;
    int nLstn;

    /* start "name caching" algo by making sure the previous system indicator
     * is invalidated.
     */
    bIsPermitted = 0;
    lstnPrev = NULL;
    memset(&frominetPrev, 0, sizeof(frominetPrev));

    /* count num listeners -- do it here in order to avoid inconsistency */
    nLstn = 0;
    for (lstn = lcnfRoot; lstn != NULL; lstn = lstn->next) ++nLstn;

    if (nLstn == 0) {
        LogError(errno, RS_RET_ERR,
                 "imudp error: we have 0 listeners, terminating"
                 "worker thread");
        ABORT_FINALIZE(RS_RET_ERR);
    }
    CHKmalloc(udpEPollEvt = calloc(nLstn, sizeof(struct epoll_event)));

    efd = create_epoll_fd();
    if (efd < 0) {
        DBGPRINTF("epoll_create1() could not create fd\n");
        ABORT_FINALIZE(RS_RET_IO_ERROR);
    }

    /* fill the epoll set - we need to do this only once, as the set
     * can not change dyamically.
     */
    i = 0;
    for (lstn = lcnfRoot; lstn != NULL; lstn = lstn->next) {
        if (lstn->sock != -1) {
            udpEPollEvt[i].events = EPOLLIN | EPOLLET;
            udpEPollEvt[i].data.ptr = lstn;
            if (epoll_ctl(efd, EPOLL_CTL_ADD, lstn->sock, &(udpEPollEvt[i])) < 0) {
                rs_strerror_r(errno, errStr, sizeof(errStr));
                LogError(errno, NO_ERRCODE, "epoll_ctrl failed on fd %d with %s\n", lstn->sock, errStr);
            }
        }
        i++;
    }

    while (1) {
        /* wait for io to become ready */
        nfds = epoll_wait(efd, currEvt, NUM_EPOLL_EVENTS, -1);
        DBGPRINTF("imudp: epoll_wait() returned with %d fds\n", nfds);

        if (thrdGetShallStop(pWrkr->pThrd) == RSTRUE) break; /* terminate input! */

        for (i = 0; i < nfds; ++i) {
            processSocket(pWrkr, currEvt[i].data.ptr, &frominetPrev, &lstnPrev, &bIsPermitted);
        }
        if (thrdGetShallStop(pWrkr->pThrd) == RSTRUE) break; /* terminate input! */
    }

finalize_it:
    if (efd >= 0) close(efd);
    if (udpEPollEvt != NULL) free(udpEPollEvt);

    RETiRet;
}
#else /* #if HAVE_EPOLL_CREATE1 */
/* this is the code for the select() interface */
static rsRetVal ATTR_NONNULL() rcvMainLoop(struct wrkrInfo_s *const __restrict__ pWrkr) {
    DEFiRet;
    int nfds;
    struct sockaddr_storage frominetPrev;
    struct lstn_s *lstnPrev;
    int bIsPermitted;
    int i = 0;
    struct lstn_s *lstn;

    DBGPRINTF("imudp uses poll() [ex-select]\n");
    /* start "name caching" algo by making sure the previous system indicator
     * is invalidated. */
    bIsPermitted = 0;
    lstnPrev = NULL;
    memset(&frominetPrev, 0, sizeof(frominetPrev));

    /* setup poll() subsystem */
    int nfd = 0;
    for (lstn = lcnfRoot; lstn != NULL; lstn = lstn->next) {
        if (lstn->sock != -1) {
            if (Debug) {
                net.debugListenInfo(lstn->sock, (char *)"UDP");
            }
            ++nfd;
        }
    }
    struct pollfd *const pollfds = calloc(nfd, sizeof(struct pollfd));
    CHKmalloc(pollfds);

    for (lstn = lcnfRoot; lstn != NULL; lstn = lstn->next) {
        assert(i < nfd);
        if (lstn->sock != -1) {
            pollfds[i].fd = lstn->sock;
            pollfds[i].events = POLLIN;
            ++i;
        }
    }

    while (1) {
        DBGPRINTF("--------imudp calling poll() on %d fds\n", nfd);
        nfds = poll(pollfds, nfd, -1);
        if (glbl.GetGlobalInputTermState() == 1) break; /* terminate input! */

        if (nfds < 0) {
            if (errno == EINTR) {
                DBGPRINTF("imudp: poll() interrupted by signal, retrying\n");
            } else {
                LogMsg(errno, RS_RET_POLL_ERR, LOG_WARNING,
                       "imudp: poll "
                       "system call failed, may cause further troubles");
            }
            nfds = 0;
        }

        i = 0;
        for (lstn = lcnfRoot; nfds && lstn != NULL; lstn = lstn->next) {
            if (lstn->sock == -1) {
                continue; /* closed listeners have no pollfds slot */
            }
            assert(i < nfd);
            if (glbl.GetGlobalInputTermState() == 1) ABORT_FINALIZE(RS_RET_FORCE_TERM); /* terminate input! */
            if (pollfds[i].revents & POLLIN) {
                processSocket(pWrkr, lstn, &frominetPrev, &lstnPrev, &bIsPermitted);
                --nfds;
            }
            ++i;
        }
        /* end of a run, back to loop for next recv() */
    }

finalize_it:
    RETiRet;
}
#endif /* #if HAVE_EPOLL_CREATE1 */


static rsRetVal createListner(es_str_t *port, struct cnfparamvals *pvals) {
    instanceConf_t *inst;
    int i;
    int bAppendPortUsed = 0;
    DEFiRet;

    CHKiRet(createInstance(&inst));
    CHKmalloc(inst->pszBindPort = (uchar *)es_str2cstr(port, NULL));
    for (i = 0; i < inppblk.nParams; ++i) {
        if (!pvals[i].bUsed) continue;
        if (!strcmp(inppblk.descr[i].name, "port")) {
            continue; /* array, handled by caller */
        } else if (!strcmp(inppblk.descr[i].name, "listenportfilename")) {
            CHKmalloc(inst->pszLstnPortFileName = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(inppblk.descr[i].name, "name")) {
            if (inst->inputname != NULL) {
                LogError(0, RS_RET_INVALID_PARAMS,
                         "imudp: name and inputname "
                         "parameter specified - only one can be used");
                ABORT_FINALIZE(RS_RET_INVALID_PARAMS);
            }
            CHKmalloc(inst->inputname = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(inppblk.descr[i].name, "name.appendport")) {
            if (bAppendPortUsed) {
                LogError(0, RS_RET_INVALID_PARAMS,
                         "imudp: name.appendport and "
                         "inputname.appendport parameter specified - only one can be used");
                ABORT_FINALIZE(RS_RET_INVALID_PARAMS);
            }
            inst->bAppendPortToInpname = (int)pvals[i].val.d.n;
            bAppendPortUsed = 1;
        } else if (!strcmp(inppblk.descr[i].name, "inputname")) {
            LogError(0, RS_RET_DEPRECATED,
                     "imudp: deprecated parameter inputname "
                     "used. Suggest to use name instead");
            if (inst->inputname != NULL) {
                LogError(0, RS_RET_INVALID_PARAMS,
                         "imudp: name and inputname "
                         "parameter specified - only one can be used");
                ABORT_FINALIZE(RS_RET_INVALID_PARAMS);
            }
            CHKmalloc(inst->inputname = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(inppblk.descr[i].name, "inputname.appendport")) {
            LogError(0, RS_RET_DEPRECATED,
                     "imudp: deprecated parameter inputname.appendport "
                     "used. Suggest to use name.appendport instead");
            if (bAppendPortUsed) {
                LogError(0, RS_RET_INVALID_PARAMS,
                         "imudp: name.appendport and "
                         "inputname.appendport parameter specified - only one can be used");
                ABORT_FINALIZE(RS_RET_INVALID_PARAMS);
            }
            bAppendPortUsed = 1;
            inst->bAppendPortToInpname = (int)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "defaulttz")) {
            CHKmalloc(inst->dfltTZ = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(inppblk.descr[i].name, "address")) {
            CHKmalloc(inst->pszBindAddr = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(inppblk.descr[i].name, "device")) {
            CHKmalloc(inst->pszBindDevice = (char *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(inppblk.descr[i].name, "ruleset")) {
            CHKmalloc(inst->pszBindRuleset = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(inppblk.descr[i].name, "ratelimit.burst")) {
            inst->ratelimitBurst = (int)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "ratelimit.interval")) {
            inst->ratelimitInterval = (int)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "ratelimit.name")) {
            CHKmalloc(inst->pszRatelimitName = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(inppblk.descr[i].name, "rcvbufsize")) {
            const uint64_t val = pvals[i].val.d.n;
            if (val > 1024 * 1024 * 1024) {
                LogError(0, RS_RET_MISSING_CNFPARAMS,
                         "imudp: rcvbufsize maximum is 1 GiB, using "
                         "default instead");
            } else {
                inst->rcvbuf = (int)val;
            }
        } else if (!strcmp(inppblk.descr[i].name, "maxmessagesize")) {
            const long long maxMsg = pvals[i].val.d.n;
            if (maxMsg < 1 || maxMsg > INT_MAX) {
                LogError(0, RS_RET_PARAM_ERROR,
                         "imudp: invalid value for 'maxMessageSize' parameter given is %lld, valid range is 1..%d",
                         maxMsg, INT_MAX);
                ABORT_FINALIZE(RS_RET_PARAM_ERROR);
            }
            inst->max_msg_size = (int)maxMsg;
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
            iRet = oversizeOptsSetMode(&inst->oversize, "imudp", (uchar *)modeStr, 0);
            free(modeStr);
            CHKiRet(iRet);
        } else if (!strcmp(inppblk.descr[i].name, "ipfreebind")) {
            inst->freebind_mode = (int)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "address.exclusive")) {
            inst->bAddressExclusive = (sbool)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "allowedsender")) {
            if (pvals[i].val.d.ar == NULL || pvals[i].val.d.ar->nmemb == 0) {
                LogError(0, RS_RET_INVALID_PARAMS, "imudp: allowedSender array must not be empty");
                ABORT_FINALIZE(RS_RET_INVALID_PARAMS);
            }
            inst->bAllowedSendersSet = 1;
            for (int j = 0; j < pvals[i].val.d.ar->nmemb; ++j) {
                uchar *sender = (uchar *)es_str2cstr(pvals[i].val.d.ar->arr[j], NULL);
                CHKmalloc(sender);
                const rsRetVal entryRet =
                    net.addAllowedSenderEntry(&inst->pAllowedSendersRoot, &inst->pAllowedSendersLast, sender);
                free(sender);
                CHKiRet(entryRet);
            }
        } else {
            dbgprintf(
                "imudp: program error, non-handled "
                "param '%s'\n",
                inppblk.descr[i].name);
        }
    }

    /* check for mutual exclusivity and apply defaults */
    if (inst->pszRatelimitName != NULL) {
        if (inst->ratelimitInterval != -1 || inst->ratelimitBurst != -1) {
            LogError(0, RS_RET_INVALID_PARAMS,
                     "imudp: ratelimit.name is mutually exclusive with "
                     "ratelimit.interval and ratelimit.burst - using ratelimit.name");
        }
        /* ensure defaults are set to "off" values that won't interfere,
         * though they should be ignored by logic using the name.
         */
        inst->ratelimitInterval = 0;
        inst->ratelimitBurst = 0;
    } else {
        if (inst->ratelimitInterval == -1) inst->ratelimitInterval = DFLT_ratelimitInterval;
        if (inst->ratelimitBurst == -1) inst->ratelimitBurst = DFLT_ratelimitBurst;
    }
    inst->validated = 1;
finalize_it:
    RETiRet;
}


BEGINnewInpInst
    struct cnfparamvals *pvals;
    int i;
    int portIdx;
    int portFileIdx;
    CODESTARTnewInpInst;
    DBGPRINTF("newInpInst (imudp)\n");

    if ((pvals = nvlstGetParams(lst, &inppblk, NULL)) == NULL) {
        ABORT_FINALIZE(RS_RET_MISSING_CNFPARAMS);
    }
    if (Debug) {
        dbgprintf("input param blk in imudp:\n");
        cnfparamsPrint(&inppblk, pvals);
    }

    portIdx = cnfparamGetIdx(&inppblk, "port");
    assert(portIdx != -1);
    portFileIdx = cnfparamGetIdx(&inppblk, "listenportfilename");
    assert(portFileIdx != -1);
    if (pvals[portFileIdx].bUsed && pvals[portIdx].val.d.ar->nmemb > 1) {
        LogError(0, RS_RET_INVALID_PARAMS,
                 "imudp: listenPortFileName cannot be used with multiple "
                 "port values; use one input per port");
        ABORT_FINALIZE(RS_RET_INVALID_PARAMS);
    }
    for (i = 0; i < pvals[portIdx].val.d.ar->nmemb; ++i) {
        CHKiRet(createListner(pvals[portIdx].val.d.ar->arr[i], pvals));
    }

finalize_it:
    CODE_STD_FINALIZERnewInpInst cnfparamvalsDestruct(pvals, &inppblk);
ENDnewInpInst


BEGINbeginCnfLoad
    CODESTARTbeginCnfLoad;
    loadModConf = pModConf;
    pModConf->pConf = pConf;
    /* init our settings */
    loadModConf->configSetViaV2Method = 0;
    loadModConf->wrkrMax = 1; /* conservative, but least msg reordering */
    loadModConf->batchSize = BATCH_SIZE_DFLT;
    loadModConf->iTimeRequery = TIME_REQUERY_DFLT;
    loadModConf->iSchedPrio = SCHED_PRIO_UNSET;
    loadModConf->pszSchedPolicy = NULL;
    loadModConf->bPreserveCase = 0; /* off */
    loadModConf->pAllowedSendersRoot = NULL;
    loadModConf->pAllowedSendersLast = NULL;
    loadModConf->bAllowedSendersSet = 0;
    bLegacyCnfModGlobalsPermitted = 1;
    /* init legacy config vars */
    cs.pszBindRuleset = NULL;
    cs.pszSchedPolicy = NULL;
    cs.pszBindAddr = NULL;
    cs.pszBindDevice = NULL;
    cs.iSchedPrio = SCHED_PRIO_UNSET;
    cs.iTimeRequery = TIME_REQUERY_DFLT;
ENDbeginCnfLoad


BEGINsetModCnf
    struct cnfparamvals *pvals = NULL;
    int i;
    int wrkrMax;
    CODESTARTsetModCnf;
    pvals = nvlstGetParams(lst, &modpblk, NULL);
    if (pvals == NULL) {
        LogError(0, RS_RET_MISSING_CNFPARAMS,
                 "imudp: error processing module "
                 "config parameters [module(...)]");
        ABORT_FINALIZE(RS_RET_MISSING_CNFPARAMS);
    }

    if (Debug) {
        dbgprintf("module (global) param blk for imudp:\n");
        cnfparamsPrint(&modpblk, pvals);
    }

    for (i = 0; i < modpblk.nParams; ++i) {
        if (!pvals[i].bUsed) continue;
        if (!strcmp(modpblk.descr[i].name, "timerequery")) {
            loadModConf->iTimeRequery = (int)pvals[i].val.d.n;
        } else if (!strcmp(modpblk.descr[i].name, "batchsize")) {
#ifdef HAVE_RECVMMSG
            CHKiRet(validate_batch_size(pvals[i].val.d.n));
            loadModConf->batchSize = (int)pvals[i].val.d.n;
#else
            DBGPRINTF("imudp: BatchSize ignored because recvmmsg() is unavailable\n");
#endif
        } else if (!strcmp(modpblk.descr[i].name, "schedulingpriority")) {
            loadModConf->iSchedPrio = (int)pvals[i].val.d.n;
        } else if (!strcmp(modpblk.descr[i].name, "schedulingpolicy")) {
            CHKmalloc(loadModConf->pszSchedPolicy = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(modpblk.descr[i].name, "threads")) {
            wrkrMax = (int)pvals[i].val.d.n;
            if (wrkrMax > MAX_WRKR_THREADS) {
                LogError(0, RS_RET_PARAM_ERROR,
                         "imudp: configured for %d"
                         "worker threads, but maximum permitted is %d",
                         wrkrMax, MAX_WRKR_THREADS);
                loadModConf->wrkrMax = MAX_WRKR_THREADS;
            } else {
                loadModConf->wrkrMax = wrkrMax;
            }
        } else if (!strcmp(modpblk.descr[i].name, "preservecase")) {
            loadModConf->bPreserveCase = (int)pvals[i].val.d.n;
        } else if (!strcmp(modpblk.descr[i].name, "allowedsender")) {
            if (pvals[i].val.d.ar == NULL || pvals[i].val.d.ar->nmemb == 0) {
                LogError(0, RS_RET_INVALID_PARAMS, "imudp: allowedSender array must not be empty");
                ABORT_FINALIZE(RS_RET_INVALID_PARAMS);
            }
            loadModConf->bAllowedSendersSet = 1;
            for (int j = 0; j < pvals[i].val.d.ar->nmemb; ++j) {
                uchar *sender = (uchar *)es_str2cstr(pvals[i].val.d.ar->arr[j], NULL);
                CHKmalloc(sender);
                const rsRetVal entryRet = net.addAllowedSenderEntry(&loadModConf->pAllowedSendersRoot,
                                                                    &loadModConf->pAllowedSendersLast, sender);
                free(sender);
                CHKiRet(entryRet);
            }
        } else {
            dbgprintf(
                "imudp: program error, non-handled "
                "param '%s' in beginCnfLoad\n",
                modpblk.descr[i].name);
        }
    }

    /* remove all of our legacy handlers, as they can not used in addition
     * the the new-style config method.
     */
    bLegacyCnfModGlobalsPermitted = 0;
    loadModConf->configSetViaV2Method = 1;

finalize_it:
    if (pvals != NULL) cnfparamvalsDestruct(pvals, &modpblk);
ENDsetModCnf

BEGINendCnfLoad
    CODESTARTendCnfLoad;
    if (!loadModConf->configSetViaV2Method) {
        /* persist module-specific settings from legacy config system */
        loadModConf->iSchedPrio = cs.iSchedPrio;
        loadModConf->iTimeRequery = cs.iTimeRequery;
        if ((cs.pszSchedPolicy != NULL) && (cs.pszSchedPolicy[0] != '\0')) {
            CHKmalloc(loadModConf->pszSchedPolicy = ustrdup(cs.pszSchedPolicy));
        }
    }

finalize_it:
    loadModConf = NULL; /* done loading */
    /* free legacy config vars */
    free(cs.pszBindRuleset);
    free(cs.pszSchedPolicy);
    free(cs.pszBindAddr);
    free(cs.pszBindDevice);
ENDendCnfLoad


BEGINcheckCnf
    instanceConf_t *inst;
    CODESTARTcheckCnf;
    CHKiRet(compute_receive_buffer_sizes(pModConf));
    checkSchedParam(pModConf); /* this can not cause fatal errors */
    for (inst = pModConf->root; inst != NULL; inst = inst->next) {
        std_checkRuleset(pModConf, inst);
    }
    if (pModConf->root == NULL) {
        LogError(0, RS_RET_NO_LISTNERS,
                 "imudp: module loaded, but "
                 "no listeners defined - no input will be gathered");
        iRet = RS_RET_NO_LISTNERS;
    }
finalize_it:
ENDcheckCnf


BEGINactivateCnfPrePrivDrop
    instanceConf_t *inst;
    CODESTARTactivateCnfPrePrivDrop;
    runModConf = pModConf;
    for (inst = runModConf->root; inst != NULL; inst = inst->next) {
        const rsRetVal local_ret = addListner(inst);
        if (runConf->globals.bRequireAllInputs && local_ret != RS_RET_OK) ABORT_FINALIZE(local_ret);
    }
    /* without a single working listener the input has nothing to do */
    if (lcnfRoot == NULL) {
        LogError(0, NO_ERRCODE,
                 "imudp: no listeners could be started, "
                 "input not activated.\n");
        ABORT_FINALIZE(RS_RET_NO_RUN);
    }

finalize_it:
    if (iRet != RS_RET_OK && runConf->globals.bRequireAllInputs) discard_udp_listeners();
ENDactivateCnfPrePrivDrop


BEGINactivateCnf
    int i;
    CODESTARTactivateCnf;
    DBGPRINTF("imudp: config params max_line %d, rcv_buf_stride %zu, rcv_buf_size %zu\n", runModConf->max_line,
              runModConf->rcv_buf_stride, runModConf->rcv_buf_size);
    for (i = 0; i < runModConf->wrkrMax; ++i) {
#ifdef HAVE_RECVMMSG
        CHKmalloc(wrkrInfo[i].recvmsg_iov = malloc(runModConf->recvmsg_iov_size));
        CHKmalloc(wrkrInfo[i].recvmsg_mmh = malloc(runModConf->recvmsg_mmh_size));
        CHKmalloc(wrkrInfo[i].frominet = malloc(runModConf->frominet_size));
#endif
        CHKmalloc(wrkrInfo[i].pRcvBuf = malloc(runModConf->rcv_buf_size));
        wrkrInfo[i].id = i;
    }
finalize_it:
ENDactivateCnf


BEGINfreeCnf
    instanceConf_t *inst, *del;
    CODESTARTfreeCnf;
    for (inst = pModConf->root; inst != NULL;) {
        free(inst->pszBindPort);
        free(inst->pszLstnPortFileName);
        free(inst->pszBindAddr);
        free(inst->pszBindDevice);
        free(inst->pszBindRuleset);
        free(inst->inputname);
        free(inst->dfltTZ);
        free(inst->pszRatelimitName);
        oversizeOptsDestruct(&inst->oversize);
        if (inst->pAllowedSendersRoot != NULL) {
            net.DestructAllowedSenders(&inst->pAllowedSendersRoot);
        }
        del = inst;
        inst = inst->next;
        free(del);
    }
    if (pModConf->pAllowedSendersRoot != NULL) {
        net.DestructAllowedSenders(&pModConf->pAllowedSendersRoot);
    }
    free(pModConf->pszSchedPolicy);
ENDfreeCnf


static void *wrkr(void *myself) {
    struct wrkrInfo_s *pWrkr = (struct wrkrInfo_s *)myself;
    uchar thrdName[32];

    snprintf((char *)thrdName, sizeof(thrdName), "imudp(w%d)", pWrkr->id);
#if defined(HAVE_PRCTL) && defined(PR_SET_NAME)
    /* set thread name - we ignore if the call fails, has no harsh consequences... */
    if (prctl(PR_SET_NAME, thrdName, 0, 0, 0) != 0) {
        DBGPRINTF("prctl failed, not setting thread name for '%s'\n", thrdName);
    }
#endif
    dbgOutputTID((char *)thrdName);

    /* Note well: the setting of scheduling parameters will not work
     * when we dropped privileges (if the user is not sufficiently
     * privileged, of course). Howerver, we can't change the
     * scheduling params in PrePrivDrop(), as at that point our thread
     * is not yet created. So at least as an interim solution, we do
     * NOT support both setting sched parameters and dropping
     * privileges within the same instance.
     */
    setSchedParams(runModConf);

    /* support statistics gathering */
    statsobj.Construct(&(pWrkr->stats));
    statsobj.SetName(pWrkr->stats, thrdName);
    statsobj.SetOrigin(pWrkr->stats, (uchar *)"imudp");
    STATSCOUNTER_INIT(pWrkr->ctrCall_recvmmsg, pWrkr->mutCtrCall_recvmmsg);
    statsobj.AddCounter(pWrkr->stats, UCHAR_CONSTANT("called.recvmmsg"), ctrType_IntCtr, CTR_FLAG_RESETTABLE,
                        &(pWrkr->ctrCall_recvmmsg));
    STATSCOUNTER_INIT(pWrkr->ctrCall_recvmsg, pWrkr->mutCtrCall_recvmsg);
    statsobj.AddCounter(pWrkr->stats, UCHAR_CONSTANT("called.recvmsg"), ctrType_IntCtr, CTR_FLAG_RESETTABLE,
                        &(pWrkr->ctrCall_recvmsg));
    STATSCOUNTER_INIT(pWrkr->ctrMsgsRcvd, pWrkr->mutCtrMsgsRcvd);
    statsobj.AddCounter(pWrkr->stats, UCHAR_CONSTANT("msgs.received"), ctrType_IntCtr, CTR_FLAG_RESETTABLE,
                        &(pWrkr->ctrMsgsRcvd));
    statsobj.ConstructFinalize(pWrkr->stats);

    rcvMainLoop(pWrkr);

    /* cleanup */
    return NULL;
}

/* This function is called to gather input.
 * In essence, it just starts the pool of workers. To save resources,
 * we run one of the workers on our own thread -- otherwise that thread would
 * just idle around and wait for the workers to finish.
 */
BEGINrunInput
    int i;
    pthread_attr_t wrkrThrdAttr;
    CODESTARTrunInput;
    pthread_attr_init(&wrkrThrdAttr);
    pthread_attr_setstacksize(&wrkrThrdAttr, 4096 * 1024);
    for (i = 0; i < runModConf->wrkrMax - 1; ++i) {
        wrkrInfo[i].pThrd = pThrd;
        wrkrInfo[i].started = 0;
        int err = pthread_create(&wrkrInfo[i].tid, &wrkrThrdAttr, wrkr, &(wrkrInfo[i]));
        if (err == 0) {
            wrkrInfo[i].started = 1;
        } else {
            LogError(err, RS_RET_SYS_ERR, "imudp: failed to create worker thread %d", i);
            thrd_report_fatal_input_failure();
        }
    }
    pthread_attr_destroy(&wrkrThrdAttr);

    wrkrInfo[i].pThrd = pThrd;
    wrkrInfo[i].id = i;
    wrkrInfo[i].started = 0;
    wrkr(&wrkrInfo[i]);

    for (i = 0; i < runModConf->wrkrMax - 1; ++i) {
        if (wrkrInfo[i].started) {
            pthread_kill(wrkrInfo[i].tid, SIGTTIN);
        }
    }
    for (i = 0; i < runModConf->wrkrMax - 1; ++i) {
        if (wrkrInfo[i].started) {
            pthread_join(wrkrInfo[i].tid, NULL);
            wrkrInfo[i].started = 0;
        }
    }
ENDrunInput


/* initialize and return if will run or not */
BEGINwillRun
    instanceConf_t *inst;
    CODESTARTwillRun;
    net.PrintAllowedSenders(1); /* UDP */
    net.HasRestrictions(UCHAR_CONSTANT("UDP"), &bDoACLCheck); /* UDP */
    if (!bDoACLCheck) {
        bDoACLCheck = runModConf->bAllowedSendersSet;
        for (inst = runModConf->root; !bDoACLCheck && inst != NULL; inst = inst->next) {
            bDoACLCheck = inst->bAllowedSendersSet;
        }
    }
ENDwillRun


BEGINafterRun
    int i;
    CODESTARTafterRun;
    /* do cleanup here */
    net.clearAllowedSenders((uchar *)"UDP");
    discard_udp_listeners();
    for (i = 0; i < runModConf->wrkrMax; ++i) {
        if (wrkrInfo[i].stats != NULL) {
            statsobj.Destruct(&(wrkrInfo[i].stats));
        }
#ifdef HAVE_RECVMMSG
        free(wrkrInfo[i].recvmsg_iov);
        free(wrkrInfo[i].recvmsg_mmh);
        free(wrkrInfo[i].frominet);
#endif
        free(wrkrInfo[i].pRcvBuf);
    }
ENDafterRun


BEGINmodExit
    CODESTARTmodExit;
    /* release what we no longer need */
    objRelease(glbl, CORE_COMPONENT);
    objRelease(statsobj, CORE_COMPONENT);
    objRelease(datetime, CORE_COMPONENT);
    objRelease(prop, CORE_COMPONENT);
    objRelease(ruleset, CORE_COMPONENT);
    objRelease(net, LM_NET_FILENAME);
ENDmodExit


BEGINisCompatibleWithFeature
    CODESTARTisCompatibleWithFeature;
    if (eFeat == sFEATURENonCancelInputTermination) iRet = RS_RET_OK;
    if (eFeat == sFEATURERepeatableConfigLoad) iRet = RS_RET_OK;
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

static rsRetVal resetConfigVariables(uchar __attribute__((unused)) * pp, void __attribute__((unused)) * pVal) {
    free(cs.pszBindAddr);
    cs.pszBindAddr = NULL;
    free(cs.pszBindDevice);
    cs.pszBindDevice = NULL;
    free(cs.pszSchedPolicy);
    cs.pszSchedPolicy = NULL;
    free(cs.pszBindRuleset);
    cs.pszBindRuleset = NULL;
    cs.iSchedPrio = SCHED_PRIO_UNSET;
    cs.iTimeRequery = TIME_REQUERY_DFLT; /* the default is to query only every second time */
    return RS_RET_OK;
}


BEGINmodInit()
    CODESTARTmodInit;
    *ipIFVersProvided = CURR_MOD_IF_VERSION; /* we only support the current interface specification */
    CODEmodInit_QueryRegCFSLineHdlr CHKiRet(objUse(glbl, CORE_COMPONENT));
    CHKiRet(objUse(statsobj, CORE_COMPONENT));
    CHKiRet(objUse(datetime, CORE_COMPONENT));
    CHKiRet(objUse(prop, CORE_COMPONENT));
    CHKiRet(objUse(ruleset, CORE_COMPONENT));
    CHKiRet(objUse(net, LM_NET_FILENAME));

    DBGPRINTF("imudp: version %s initializing\n", VERSION);
#ifdef HAVE_RECVMMSG
    DBGPRINTF("imdup: support for recvmmsg() present\n");
#endif

    /* register config file handlers */
    CHKiRet(omsdRegCFSLineHdlr((uchar *)"inputudpserverbindruleset", 0, eCmdHdlrGetWord, NULL, &cs.pszBindRuleset,
                               STD_LOADABLE_MODULE_ID));
    CHKiRet(omsdRegCFSLineHdlr((uchar *)"udpserverrun", 0, eCmdHdlrGetWord, addInstance, NULL, STD_LOADABLE_MODULE_ID));
    CHKiRet(omsdRegCFSLineHdlr((uchar *)"udpserveraddress", 0, eCmdHdlrGetWord, NULL, &cs.pszBindAddr,
                               STD_LOADABLE_MODULE_ID));
    /* module-global config params - will be disabled in configs that are loaded
     * via module(...).
     */
    CHKiRet(regCfSysLineHdlr2((uchar *)"imudpschedulingpolicy", 0, eCmdHdlrGetWord, NULL, &cs.pszSchedPolicy,
                              STD_LOADABLE_MODULE_ID, &bLegacyCnfModGlobalsPermitted));
    CHKiRet(regCfSysLineHdlr2((uchar *)"imudpschedulingpriority", 0, eCmdHdlrInt, NULL, &cs.iSchedPrio,
                              STD_LOADABLE_MODULE_ID, &bLegacyCnfModGlobalsPermitted));
    CHKiRet(regCfSysLineHdlr2((uchar *)"udpservertimerequery", 0, eCmdHdlrNonNegInt, NULL, &cs.iTimeRequery,
                              STD_LOADABLE_MODULE_ID, &bLegacyCnfModGlobalsPermitted));

    CHKiRet(omsdRegCFSLineHdlr((uchar *)"resetconfigvariables", 1, eCmdHdlrCustomHandler, resetConfigVariables, NULL,
                               STD_LOADABLE_MODULE_ID));
ENDmodInit
/* vim:set ai:
 */
