/* SPDX-License-Identifier: Apache-2.0 */
/* imuxsock.c
 * This is the implementation of the Unix sockets input module.
 *
 * NOTE: read comments in module-template.h to understand how this file
 *       works!
 *
 * File begun on 2007-12-20 by RGerhards (extracted from syslogd.c)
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
#ifdef __sun
    #define _XPG4_2
#endif
#include "config.h"
#include <stdlib.h>
#include <limits.h>
#include <inttypes.h>
#include <stddef.h>
#include <stdio.h>
#include <ctype.h>
#include <assert.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <signal.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/socket.h>
#ifdef HAVE_LIBSYSTEMD
    #include <systemd/sd-daemon.h>
#endif
#if defined(__FreeBSD__)
    #include <sys/param.h>
#endif
#include "rsyslog.h"
#include "socket_mode.h"
#include "dirty.h"
#include "cfsysline.h"
#include "unicode-helper.h"
#include "module-template.h"
#include "srUtils.h"
#include "errmsg.h"
#include "net.h"
#include "glbl.h"
#include "msg.h"
#include "parser.h"
#include "prop.h"
#include "debug.h"
#include "ruleset.h"
#include "unlimited_select.h"
#include "statsobj.h"
#include "datetime.h"
#include "hashtable.h"
#include "hashtable_itr.h"
#include "ratelimit.h"


MODULE_TYPE_INPUT;
MODULE_TYPE_NOKEEP;
MODULE_CNFNAME("imuxsock")

/* defines */
#ifndef _PATH_LOG
    #ifdef BSD
        #define _PATH_LOG "/var/run/log"
    #else
        #define _PATH_LOG "/dev/log"
    #endif
#endif
/* socket where the systemd journal hands messages to a classic syslog daemon */
#ifndef JOURNAL_SYSLOG_SOCKET
    #define JOURNAL_SYSLOG_SOCKET "/run/systemd/journal/syslog"
#endif
#define UNSET -1 /* to indicate a value has not been configured */

/* forward definitions */
static rsRetVal resetConfigVariables(uchar __attribute__((unused)) * pp, void __attribute__((unused)) * pVal);

#if defined(_AIX)
    #define ucred ucred_t
#endif
/* emulate struct ucred for platforms that do not have it */
#ifndef HAVE_SCM_CREDENTIALS
struct ucred {
    int pid;
    uid_t uid;
    gid_t gid;
};
#endif

/* Module static data */
DEF_IMOD_STATIC_DATA;
DEFobjCurrIf(glbl) DEFobjCurrIf(prop) DEFobjCurrIf(net) DEFobjCurrIf(parser) DEFobjCurrIf(datetime)
    DEFobjCurrIf(statsobj) DEFobjCurrIf(ruleset)


        statsobj_t *modStats;
STATSCOUNTER_DEF(ctrSubmit, mutCtrSubmit)
STATSCOUNTER_DEF(ctrLostRatelimit, mutCtrLostRatelimit)
STATSCOUNTER_DEF(ctrNumRatelimiters, mutCtrNumRatelimiters)


/* a very simple "hash function" for process IDs - we simply use the
 * pid itself: it is quite expected that all pids may log some time, but
 * from a collision point of view it is likely that long-running daemons
 * start early and so will stay right in the top spots of the
 * collision list.
 */
static unsigned int hash_from_key_fn(void *k) {
    return ((unsigned)*((pid_t *)k));
}

static int key_equals_fn(void *key1, void *key2) {
    return *((pid_t *)key1) == *((pid_t *)key2);
}


/* structure to describe a specific listener */
typedef struct lstn_s {
    uchar *sockName; /* read-only after startup */
    prop_t *hostName; /* host-name override - if set, use this instead of actual name */
    int fd; /* read-only after startup */
    int flags; /* should parser parse host name?  read-only after startup */
    int flowCtl; /* flow control settings for this socket */
    unsigned int ratelimitInterval;
    unsigned int ratelimitBurst;
    ratelimit_t *dflt_ratelimiter; /*ratelimiter to apply if none else is to be used */
    intTiny ratelimitSev; /* severity level (and below) for which rate-limiting shall apply */
    struct hashtable *ht; /* our hashtable for rate-limiting */
    sbool bParseHost; /* should parser parse host name?  read-only after startup */
    sbool bCreatePath; /* auto-creation of socket directory? */
    sbool bUseCreds; /* pull original creator credentials from socket */
    sbool bAnnotate; /* annotate events with trusted properties */
    sbool bParseTrusted; /* parse trusted properties */
    sbool bWritePid; /* write original PID into tag */
    sbool bDiscardOwnMsgs; /* discard messages that originated from ourselves */
    sbool bUseSysTimeStamp; /* use timestamp from system (instead of from message) */
    sbool bUnlink; /* unlink&re-create socket at start and end of processing */
    sbool created_here; /* pathname bound during this activation */
    sbool bUseSpecialParser; /* use "canned" log socket parser instead of parser chain? */
    ruleset_t *pRuleset;
} lstn_t;
static lstn_t *listeners;

static void removePidRatelimiter(lstn_t *pLstn, pid_t pid);
static void prunePidRatelimiters(lstn_t *pLstn);
static void enforcePidRatelimiterCap(lstn_t *pLstn);
static void releasePidRatelimiterCache(lstn_t *pLstn);

static prop_t *pLocalHostIP = NULL; /* there is only one global IP for all internally-generated messages */
static prop_t *pInputName = NULL; /* our inputName currently is always "imuxsock", and this will hold it */
static int startIndexUxLocalSockets; /* process fd from that index on (used to
                                      * suppress local logging. rgerhards 2005-08-01
                                      * read-only after startup
                                      */
static int nfd = 1; /* number of active unix sockets  (socket 0 is always reserved for the system
            socket, even if it is not enabled. */

#ifdef HAVE_LIBSYSTEMD
static int n_systemd_fds = 0; /* number of sockets passed in by systemd (socket activation) */

/* Is fd one of the sockets that systemd passed to us? */
static int is_systemd_fd(const int fd) {
    return n_systemd_fds > 0 && fd >= SD_LISTEN_FDS_START && fd < SD_LISTEN_FDS_START + n_systemd_fds;
}

/* Return the passed-in systemd datagram socket bound to sockName, or -1. */
static int find_systemd_socket(const uchar *const sockName) {
    for (int fd = SD_LISTEN_FDS_START; fd < SD_LISTEN_FDS_START + n_systemd_fds; ++fd) {
        if (sd_is_socket_unix(fd, SOCK_DGRAM, -1, (const char *)sockName, 0) > 0) {
            /* helper programs started by us must not inherit the socket */
            (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
            return fd;
        }
    }
    return -1;
}

/* Ask systemd which sockets it passed to us; call once at startup. */
static rsRetVal init_systemd_sockets(void) {
    DEFiRet;
    n_systemd_fds = sd_listen_fds(0);
    if (n_systemd_fds < 0) {
        LogError(-n_systemd_fds, NO_ERRCODE, "imuxsock: Failed to acquire systemd socket");
        n_systemd_fds = 0;
        ABORT_FINALIZE(RS_RET_ERR_CRE_AFUX);
    }
finalize_it:
    RETiRet;
}

/* Under systemd, the journal forwards to this socket instead of /dev/log. */
static int journal_syslog_socket_usable(void) {
    struct stat st;
    return sd_booted() && stat(JOURNAL_SYSLOG_SOCKET, &st) == 0 && S_ISSOCK(st.st_mode);
}
#else
static int is_systemd_fd(const int fd) {
    (void)fd;
    return 0;
}
#endif

#if (defined(__FreeBSD__) && (__FreeBSD_version >= 1200061))
    #define DFLT_bUseSpecialParser 0
#else
    #define DFLT_bUseSpecialParser 1
#endif
#define DFLT_bCreatePath 0
#define DFLT_ratelimitInterval 0
#define DFLT_ratelimitBurst 200
#define DFLT_ratelimitSeverity 1 /* do not rate-limit emergency messages */
/*
 * Bound per-PID ratelimiter state so a stream of short-lived local senders
 * cannot grow the cache without limit for the lifetime of the daemon.
 */
#define MAX_DYNAMIC_RATELIMITERS 4096U
/* config vars for the legacy config system */
static struct configSettings_s {
    int bOmitLocalLogging;
    uchar *pLogSockName;
    uchar *pLogHostName; /* host name to use with this socket */
    int bUseFlowCtl; /* use flow control or not (if yes, only LIGHT is used!) */
    int bUseFlowCtlSysSock;
    int bIgnoreTimestamp; /* ignore timestamps present in the incoming message? */
    int bIgnoreTimestampSysSock;
    int bUseSysTimeStamp; /* use timestamp from system (rather than from message) */
    int bUseSysTimeStampSysSock; /* same, for system log socket */
    int bWritePid; /* use credentials from recvmsg() and fixup PID in TAG */
    int bWritePidSysSock; /* use credentials from recvmsg() and fixup PID in TAG */
    int bCreatePath; /* auto-create socket path? */
    unsigned int ratelimitInterval; /* interval in seconds, 0 = off */
    unsigned int ratelimitIntervalSysSock;
    unsigned int ratelimitBurst; /* max nbr of messages in interval */
    unsigned int ratelimitBurstSysSock;
    int ratelimitSeverity;
    int ratelimitSeveritySysSock;
    int bAnnotate; /* annotate trusted properties */
    int bAnnotateSysSock; /* same, for system log socket */
    int bParseTrusted; /* parse trusted properties */
} cs;

/* config vars for the v2 config system (rsyslog v6+) */
struct instanceConf_s {
    uchar *sockName;
    uchar *pLogHostName; /* host name to use with this socket */
    sbool bUseFlowCtl; /* use flow control or not (if yes, only LIGHT is used! */
    sbool bIgnoreTimestamp; /* ignore timestamps present in the incoming message? */
    sbool bWritePid; /* use credentials from recvmsg() and fixup PID in TAG */
    sbool bUseSysTimeStamp; /* use timestamp from system (instead of from message) */
    int bCreatePath; /* auto-create socket path? */
    int ratelimitInterval; /* interval in seconds, 0 = off */
    int ratelimitBurst; /* max nbr of messages in interval */
    int ratelimitSeverity;
    uchar *pszRatelimitName;
    int bAnnotate; /* annotate trusted properties */
    int bParseTrusted; /* parse trusted properties */
    sbool bDiscardOwnMsgs; /* discard messages that originated from our own pid? */
    sbool bUnlink;
    sbool bUseSpecialParser;
    sbool bParseHost;
    uchar *pszBindRuleset; /* name of ruleset to bind to */
    ruleset_t *pBindRuleset; /* ruleset to bind listener to (use system default if unspecified) */
    struct instanceConf_s *next;
};

struct modConfData_s {
    rsconf_t *pConf; /* our overall config object */
    instanceConf_t *root, *tail;
    uchar *pLogSockName;
    int ratelimitIntervalSysSock;
    int ratelimitBurstSysSock;
    int ratelimitSeveritySysSock;
    uchar *pszRatelimitNameSysSock;
    int bAnnotateSysSock;
    int bParseTrusted;
    int bUseSpecialParser;
    int bParseHost;
    sbool bIgnoreTimestamp; /* ignore timestamps present in the incoming message? */
    sbool bUseFlowCtl; /* use flow control or not (if yes, only LIGHT is used! */
    sbool bOmitLocalLogging;
    sbool bWritePidSysSock;
    sbool bUseSysTimeStamp;
    sbool bDiscardOwnMsgs;
    sbool configSetViaV2Method;
    sbool bUnlink;
};
static modConfData_t *loadModConf = NULL; /* modConf ptr to use for the current load process */
static modConfData_t *runModConf = NULL; /* modConf ptr to use for the current load process */

/* module-global parameters */
static struct cnfparamdescr modpdescr[] = {{"syssock.use", eCmdHdlrBinary, 0},
                                           {"syssock.name", eCmdHdlrGetWord, 0},
                                           {"syssock.unlink", eCmdHdlrBinary, 0},
                                           {"syssock.ignoretimestamp", eCmdHdlrBinary, 0},
                                           {"syssock.ignoreownmessages", eCmdHdlrBinary, 0},
                                           {"syssock.flowcontrol", eCmdHdlrBinary, 0},
                                           {"syssock.usesystimestamp", eCmdHdlrBinary, 0},
                                           {"syssock.annotate", eCmdHdlrBinary, 0},
                                           {"syssock.parsetrusted", eCmdHdlrBinary, 0},
                                           {"syssock.usespecialparser", eCmdHdlrBinary, 0},
                                           {"syssock.parsehostname", eCmdHdlrBinary, 0},
                                           {"syssock.usepidfromsystem", eCmdHdlrBinary, 0},
                                           {"syssock.ratelimit.interval", eCmdHdlrInt, 0},
                                           {"syssock.ratelimit.burst", eCmdHdlrInt, 0},
                                           {"syssock.ratelimit.severity", eCmdHdlrInt, 0},
                                           {"syssock.ratelimit.name", eCmdHdlrString, 0}};
static struct cnfparamblk modpblk = {CNFPARAMBLK_VERSION, sizeof(modpdescr) / sizeof(struct cnfparamdescr), modpdescr};

/* input instance parameters */
static struct cnfparamdescr inppdescr[] = {
    {"socket", eCmdHdlrString, 0}, /* legacy: addunixlistensocket */
    {"unlink", eCmdHdlrBinary, 0},        {"createpath", eCmdHdlrBinary, 0},
    {"parsetrusted", eCmdHdlrBinary, 0},  {"ignoreownmessages", eCmdHdlrBinary, 0},
    {"hostname", eCmdHdlrString, 0},      {"ignoretimestamp", eCmdHdlrBinary, 0},
    {"flowcontrol", eCmdHdlrBinary, 0},   {"usesystimestamp", eCmdHdlrBinary, 0},
    {"annotate", eCmdHdlrBinary, 0},      {"usespecialparser", eCmdHdlrBinary, 0},
    {"parsehostname", eCmdHdlrBinary, 0}, {"usepidfromsystem", eCmdHdlrBinary, 0},
    {"ruleset", eCmdHdlrString, 0},       {"ratelimit.interval", eCmdHdlrInt, 0},
    {"ratelimit.burst", eCmdHdlrInt, 0},  {"ratelimit.severity", eCmdHdlrInt, 0},
    {"ratelimit.name", eCmdHdlrString, 0}};
static struct cnfparamblk inppblk = {CNFPARAMBLK_VERSION, sizeof(inppdescr) / sizeof(struct cnfparamdescr), inppdescr};

#include "im-helper.h" /* must be included AFTER the type definitions! */

static int bLegacyCnfModGlobalsPermitted; /* are legacy module-global config parameters permitted? */


/* create input instance, set default parameters, and
 * add it to the list of instances.
 */
static rsRetVal createInstance(instanceConf_t **pinst) {
    instanceConf_t *inst;
    DEFiRet;
    CHKmalloc(inst = malloc(sizeof(instanceConf_t)));
    inst->sockName = NULL;
    inst->pLogHostName = NULL;
    inst->pszBindRuleset = NULL;
    inst->pBindRuleset = NULL;
    inst->ratelimitInterval = -1;
    inst->ratelimitBurst = -1;
    inst->ratelimitSeverity = DFLT_ratelimitSeverity;
    inst->pszRatelimitName = NULL;
    inst->bUseFlowCtl = 0;
    inst->bUseSpecialParser = DFLT_bUseSpecialParser;
    inst->bParseHost = UNSET;
    inst->bIgnoreTimestamp = 1;
    inst->bCreatePath = DFLT_bCreatePath;
    inst->bUseSysTimeStamp = 1;
    inst->bWritePid = 0;
    inst->bAnnotate = 0;
    inst->bParseTrusted = 0;
    inst->bDiscardOwnMsgs = loadModConf->pConf->globals.bProcessInternalMessages;
    inst->bUnlink = 1;
    inst->next = NULL;

    /* node created, let's add to config */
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


/* This function is called when a new listen socket instance shall be added to
 * the current config object via the legacy config system. It just shuffles
 * all parameters to the listener in-memory instance.
 * rgerhards, 2011-05-12
 */
static rsRetVal addInstance(void __attribute__((unused)) * pVal, uchar *pNewVal) {
    instanceConf_t *inst;
    DEFiRet;

    if (pNewVal == NULL || pNewVal[0] == '\0') {
        LogError(0, RS_RET_SOCKNAME_MISSING,
                 "imuxsock: socket name must be specified, "
                 "but is not - listener not created\n");
        if (pNewVal != NULL) free(pNewVal);
        ABORT_FINALIZE(RS_RET_SOCKNAME_MISSING);
    }

    CHKiRet(createInstance(&inst));
    inst->sockName = pNewVal;
    inst->ratelimitInterval = cs.ratelimitInterval;
    inst->pLogHostName = cs.pLogHostName;
    inst->ratelimitBurst = cs.ratelimitBurst;
    inst->ratelimitSeverity = cs.ratelimitSeverity;
    inst->bUseFlowCtl = cs.bUseFlowCtl;
    inst->bIgnoreTimestamp = cs.bIgnoreTimestamp;
    inst->bCreatePath = cs.bCreatePath;
    inst->bUseSysTimeStamp = cs.bUseSysTimeStamp;
    inst->bWritePid = cs.bWritePid;
    inst->bAnnotate = cs.bAnnotate;
    inst->bParseTrusted = cs.bParseTrusted;
    inst->bParseHost = UNSET;
    inst->next = NULL;

    /* Transfer the configured hostname to this instance. */
    cs.pLogHostName = NULL;

finalize_it:
    RETiRet;
}


/* add an additional listen socket.
 * added capability to specify hostname for socket -- rgerhards, 2008-08-01
 */
static rsRetVal addListner(instanceConf_t *inst) {
    DEFiRet;

    if (inst->bParseHost == UNSET) {
        if (*inst->sockName == ':') {
            listeners[nfd].bParseHost = 1;
        } else {
            listeners[nfd].bParseHost = 0;
        }
    } else {
        listeners[nfd].bParseHost = inst->bParseHost;
    }
    if (inst->pLogHostName == NULL) {
        listeners[nfd].hostName = NULL;
    } else {
        CHKiRet(prop.Construct(&(listeners[nfd].hostName)));
        CHKiRet(prop.SetString(listeners[nfd].hostName, inst->pLogHostName, ustrlen(inst->pLogHostName)));
        CHKiRet(prop.ConstructFinalize(listeners[nfd].hostName));
    }
    if (inst->ratelimitInterval > 0) {
        if ((listeners[nfd].ht =
                 create_hashtable(100, hash_from_key_fn, key_equals_fn, (void (*)(void *))ratelimitDestruct)) == NULL) {
            /* in this case, we simply turn off rate-limiting */
            DBGPRINTF(
                "imuxsock: turning off rate limiting because we could not "
                "create hash table\n");
            inst->ratelimitInterval = 0;
            free(inst->pszRatelimitName);
            inst->pszRatelimitName = NULL;
        }
    } else {
        listeners[nfd].ht = NULL;
    }
    listeners[nfd].ratelimitInterval = inst->ratelimitInterval;
    listeners[nfd].ratelimitBurst = inst->ratelimitBurst;
    listeners[nfd].ratelimitSev = inst->ratelimitSeverity;
    listeners[nfd].flowCtl = inst->bUseFlowCtl ? eFLOWCTL_LIGHT_DELAY : eFLOWCTL_NO_DELAY;
    listeners[nfd].flags = inst->bIgnoreTimestamp ? IGNDATE : NOFLAG;
    listeners[nfd].bCreatePath = inst->bCreatePath;
    listeners[nfd].sockName = ustrdup(inst->sockName);
    listeners[nfd].bUseCreds = (inst->bDiscardOwnMsgs || inst->bWritePid || inst->ratelimitInterval > 0 ||
                                inst->bAnnotate || inst->bUseSysTimeStamp)
                                   ? 1
                                   : 0;
    listeners[nfd].bAnnotate = inst->bAnnotate;
    listeners[nfd].bParseTrusted = inst->bParseTrusted;
    listeners[nfd].bDiscardOwnMsgs = inst->bDiscardOwnMsgs;
    listeners[nfd].bUnlink = inst->bUnlink;
    listeners[nfd].bWritePid = inst->bWritePid;
    listeners[nfd].bUseSysTimeStamp = inst->bUseSysTimeStamp;
    listeners[nfd].bUseSpecialParser = inst->bUseSpecialParser;
    listeners[nfd].pRuleset = inst->pBindRuleset;
    if (inst->pszRatelimitName != NULL) {
        CHKiRet(ratelimitNewFromConfig(&listeners[nfd].dflt_ratelimiter, runModConf->pConf,
                                       (char *)inst->pszRatelimitName, "imuxsock", NULL));
    } else {
        CHKiRet(ratelimitNew(&listeners[nfd].dflt_ratelimiter, "imuxsock", NULL));
        ratelimitSetLinuxLike(listeners[nfd].dflt_ratelimiter, listeners[nfd].ratelimitInterval,
                              listeners[nfd].ratelimitBurst);
        ratelimitSetSeverity(listeners[nfd].dflt_ratelimiter, listeners[nfd].ratelimitSev);
    }
    nfd++;

finalize_it:
    RETiRet;
}


static void discardLogSockets(void) {
    for (int i = startIndexUxLocalSockets; i < nfd; ++i) {
        lstn_t *const listener = &listeners[i];
        if (i != 0) {
            /* The system socket borrows the configured name. Additional listeners own it. */
            free(listener->sockName);
            listener->sockName = NULL;
            if (listener->hostName != NULL) prop.Destruct(&listener->hostName);
        }
        releasePidRatelimiterCache(listener);
        ratelimitDestruct(listener->dflt_ratelimiter);
    }
}

/* Remove an existing filesystem entry at a listener socket path.
 * Only sockets and symbolic links (e.g. a /dev/log link) are removed. Any other
 * file type is left in place, so that a mistyped Socket= path cannot delete a
 * regular file. Socket creation then fails with "address in use".
 *
 * Note: lstat() and unlink() are not atomic, so the entry could be swapped
 * in between. This is accepted: POSIX has no "unlink only if same inode",
 * unlink() never follows links, and anyone able to swap the entry already
 * has write access to its directory and could remove it directly. The check
 * guards against misconfiguration, not against a concurrent local attacker.
 */
static void unlinkSocketPath(const uchar *const path) {
    struct stat st;

    if (lstat((const char *)path, &st) != 0) {
        return; /* nothing to remove */
    }
    if (!S_ISSOCK(st.st_mode) && !S_ISLNK(st.st_mode)) {
        LogError(0, RS_RET_ERR_CRE_AFUX, "imuxsock: not removing '%s': path exists and is not a socket", path);
        return;
    }
    if (unlink((const char *)path) != 0 && errno != ENOENT) {
        LogError(errno, RS_RET_ERR_CRE_AFUX, "imuxsock: cannot remove '%s'", path);
    }
}


static rsRetVal createLogSocket(lstn_t *listener) {
    const char *const path = (const char *)listener->sockName;
    struct sockaddr_un address = {.sun_family = AF_UNIX};
    const size_t path_length = strnlen(path, sizeof(address.sun_path));
    int fd = -1;
    int error;
    if (path_length == 0) {
        error = EINVAL;
        goto fail;
    }
    if (path_length == sizeof(address.sun_path)) {
        error = ENAMETOOLONG;
        goto fail;
    }

    memcpy(address.sun_path, path, path_length + 1);
    /* Match SUN_LEN without relying on a platform macro that takes a member
     * address through a null pointer. The pathname length excludes its NUL. */
    const size_t address_length = offsetof(struct sockaddr_un, sun_path) + path_length;

    fd = socket(AF_UNIX, SOCK_DGRAM, 0);
    if (fd < 0) {
        error = errno;
        goto fail;
    }
    if (listener->bUnlink) unlinkSocketPath(listener->sockName);
    if (listener->bCreatePath) makeFileParentDirs(listener->sockName, path_length, 0755, -1, -1, 0, 0);
    if (bind(fd, (const struct sockaddr *)&address, (socklen_t)address_length) < 0) {
        error = errno;
        goto fail;
    }
    if (setSocketMode(path, 0666) < 0) {
        error = errno;
        unlinkSocketPath(listener->sockName);
        goto fail;
    }

    listener->fd = fd;
    listener->created_here = 1;
    return RS_RET_OK;

fail:
    if (fd >= 0) close(fd);
    if (error == EADDRINUSE && !listener->bUnlink) {
        LogError(
            error, RS_RET_ERR_CRE_AFUX,
            "cannot create '%s': socket path already exists and Unlink=\"off\" prevents rsyslog from replacing it; "
            "remove the stale socket or set Unlink=\"on\" if rsyslog should manage this socket",
            path);
    } else {
        LogError(error, RS_RET_ERR_CRE_AFUX, "imuxsock: cannot create '%s'", path);
    }
    errno = error;
    return RS_RET_ERR_CRE_AFUX;
}

static rsRetVal openLogSocket(lstn_t *pLstn) {
    DEFiRet;
#ifdef HAVE_SCM_CREDENTIALS
    int one;
#endif /* HAVE_SCM_CREDENTIALS */

    pLstn->created_here = 0;
    if (pLstn->sockName[0] == '\0') return -1;

    pLstn->fd = -1;

#ifdef HAVE_LIBSYSTEMD
    pLstn->fd = find_systemd_socket(pLstn->sockName);
    if (pLstn->fd != -1) {
        LogMsg(0, NO_ERRCODE, LOG_INFO, "imuxsock: Acquired UNIX socket '%s' (fd %d) from systemd.\n", pLstn->sockName,
               pLstn->fd);
    }
#endif

    if (pLstn->fd == -1) {
        CHKiRet(createLogSocket(pLstn));
        assert(pLstn->fd != -1); /* else createLogSocket() should have failed! */
    }

#ifdef HAVE_SCM_CREDENTIALS
    if (pLstn->bUseCreds) {
        one = 1;
        if (setsockopt(pLstn->fd, SOL_SOCKET, SO_PASSCRED, &one, (socklen_t)sizeof(one)) != 0) {
            LogError(errno, NO_ERRCODE, "set SO_PASSCRED failed on '%s'", pLstn->sockName);
            pLstn->bUseCreds = 0;
        }
    #ifdef HAVE_SO_TIMESTAMP
        if (setsockopt(pLstn->fd, SOL_SOCKET, SO_TIMESTAMP, &one, sizeof(one)) != 0) {
            LogError(errno, NO_ERRCODE, "set SO_TIMESTAMP failed on '%s'", pLstn->sockName);
        }
    #endif
    }
#else /* HAVE_SCM_CREDENTIALS */
    pLstn->bUseCreds = 0;
    pLstn->bAnnotate = 0;
#endif /* HAVE_SCM_CREDENTIALS */

finalize_it:
    if (iRet != RS_RET_OK) {
        if (pLstn->fd != -1) {
            close(pLstn->fd);
            pLstn->fd = -1;
        }
    }

    RETiRet;
}


static void format_ratelimit_label(char *label, size_t capacity, pid_t pid) {
    const unsigned long decimal_pid = (unsigned long)pid;
    char path[64];
    const int path_length = snprintf(path, sizeof(path), "/proc/%lu/cmdline", decimal_pid);
    if (path_length >= 0 && (size_t)path_length < sizeof(path)) {
        const int fd = open(path, O_RDONLY);
        if (fd >= 0) {
            char command[256];
            const ssize_t count = read(fd, command, sizeof(command) - 1);
            close(fd);
            if (count > 0) {
                command[count] = '\0';
                snprintf(label, capacity, "pid: %lu, name: %s", decimal_pid, command);
                return;
            }
        }
    }

    snprintf(label, capacity, "pid: %lu", decimal_pid);
}

/* Each listener owns its per-PID cache and the fallback limiter used if a PID cannot be cached. */
static ratelimit_t *find_socket_ratelimiter(lstn_t *listener, const struct ucred *cred) {
    ratelimit_t *rate;
    if (cred == NULL || listener->ht == NULL) return listener->dflt_ratelimiter;
    pid_t pid = cred->pid;
    rate = hashtable_search(listener->ht, &pid);
    if (rate != NULL) return rate;

    prunePidRatelimiters(listener);
    enforcePidRatelimiterCap(listener);
    char label[512];
    format_ratelimit_label(label, sizeof(label), pid);
    if (ratelimitNew(&rate, "imuxsock", label) != RS_RET_OK) return listener->dflt_ratelimiter;
    ratelimitSetLinuxLike(rate, listener->ratelimitInterval, listener->ratelimitBurst);
    ratelimitSetSeverity(rate, listener->ratelimitSev);
    pid_t *key = malloc(sizeof(*key));
    if (key != NULL) {
        *key = pid;
        if (hashtable_insert(listener->ht, key, rate)) {
            STATSCOUNTER_INC(ctrNumRatelimiters, mutCtrNumRatelimiters);
            return rate;
        }
        free(key);
    }
    ratelimitDestruct(rate);
    return listener->dflt_ratelimiter;
}

static void removePidRatelimiter(lstn_t *pLstn, pid_t pid) {
    ratelimit_t *rl;

    assert(pLstn != NULL);
    if (pLstn == NULL || pLstn->ht == NULL) {
        return;
    }

    rl = hashtable_remove(pLstn->ht, &pid);
    if (rl != NULL) {
        ratelimitDestruct(rl);
        STATSCOUNTER_DEC(ctrNumRatelimiters, mutCtrNumRatelimiters);
    }
}

static void prunePidRatelimiters(lstn_t *pLstn) {
    struct hashtable_itr *itr;

    assert(pLstn != NULL);
    if (pLstn == NULL || pLstn->ht == NULL || hashtable_count(pLstn->ht) == 0) {
        return;
    }

    itr = hashtable_iterator(pLstn->ht);
    if (itr == NULL) {
        return;
    }

    while (itr->e != NULL) {
        const pid_t pid = *((pid_t *)hashtable_iterator_key(itr));
        ratelimit_t *rl = hashtable_iterator_value(itr);
        const int is_alive = (kill(pid, 0) == 0 || errno == EPERM);

        if (!is_alive) {
            hashtable_iterator_remove(itr);
            ratelimitDestruct(rl);
            STATSCOUNTER_DEC(ctrNumRatelimiters, mutCtrNumRatelimiters);
        } else if (!hashtable_iterator_advance(itr)) {
            break;
        }
    }

    free(itr);
}

static void enforcePidRatelimiterCap(lstn_t *pLstn) {
    struct hashtable_itr *itr;
    pid_t pid;

    assert(pLstn != NULL);
    if (pLstn == NULL || pLstn->ht == NULL || hashtable_count(pLstn->ht) < MAX_DYNAMIC_RATELIMITERS) {
        return;
    }

    itr = hashtable_iterator(pLstn->ht);
    if (itr == NULL || itr->e == NULL) {
        free(itr);
        return;
    }

    pid = *((pid_t *)hashtable_iterator_key(itr));
    free(itr);

    DBGPRINTF("imuxsock: evicting pid %lu ratelimiter to keep cache bounded\n", (unsigned long)pid);
    removePidRatelimiter(pLstn, pid);
}

static void releasePidRatelimiterCache(lstn_t *pLstn) {
    unsigned int i;
    unsigned int count;

    assert(pLstn != NULL);
    if (pLstn == NULL || pLstn->ht == NULL) {
        return;
    }

    count = hashtable_count(pLstn->ht);
    hashtable_destroy(pLstn->ht, 1);
    pLstn->ht = NULL;
    for (i = 0; i < count; ++i) {
        STATSCOUNTER_DEC(ctrNumRatelimiters, mutCtrNumRatelimiters);
    }
}


/* patch correct pid into tag. bufTAG MUST be CONF_TAG_MAXSIZE long!
 */
static void fixPID(uchar *bufTAG, int *lenTag, struct ucred *cred) {
    int i;
    char bufPID[16];
    int lenPID;

    if (cred == NULL) return;

    lenPID = snprintf(bufPID, sizeof(bufPID), "[%lu]:", (unsigned long)cred->pid);

    for (i = 0; i < *lenTag && bufTAG[i] != '['; ++i) /*JUST SKIP*/
        ;

    if (i == *lenTag) {
        if (i > 0 && bufTAG[i - 1] == ':') --i;
    }

    if (i + lenPID > CONF_TAG_MAXSIZE) {
        /* The kernel PID does not fit. If the sender supplied its own
         * "[pid]" part, drop it: otherwise the sender-controlled PID would
         * survive although UsePIDFromSystem is on. A tag without "[" carries
         * no PID and is left unchanged.
         */
        if (i < *lenTag && bufTAG[i] == '[') {
            bufTAG[i] = '\0';
            *lenTag = i;
        }
        return;
    }

    memcpy(bufTAG + i, bufPID, lenPID);
    *lenTag = i + lenPID;
}


/* Get an "trusted property" from the system. Returns an empty string if the
 * property can not be obtained. Inspired by similiar functionality inside
 * journald. Currently works with Linux /proc filesystem, only.
 */
static rsRetVal getTrustedProp(struct ucred *cred, const char *propName, uchar *buf, size_t lenBuf, int *lenProp) {
    int fd;
    int i;
    int lenRead;
    char namebuf[1024];
    DEFiRet;

    if (snprintf(namebuf, sizeof(namebuf), "/proc/%lu/%s", (long unsigned)cred->pid, propName) >=
        (int)sizeof(namebuf)) {
        ABORT_FINALIZE(RS_RET_ERR);
    }

    if ((fd = open(namebuf, O_RDONLY)) == -1) {
        DBGPRINTF("error reading '%s'\n", namebuf);
        ABORT_FINALIZE(RS_RET_ERR);
    }
    if ((lenRead = read(fd, buf, lenBuf - 1)) == -1) {
        DBGPRINTF("error reading file data for '%s'\n", namebuf);
        close(fd);
        ABORT_FINALIZE(RS_RET_ERR);
    }

    /* we strip after the first \n */
    for (i = 0; i < lenRead; ++i) {
        if (buf[i] == '\n')
            break;
        else if (iscntrl(buf[i]))
            buf[i] = ' ';
    }
    buf[i] = '\0';
    *lenProp = i;

    close(fd);

finalize_it:
    RETiRet;
}


/* read the exe trusted property path (so far, /proc fs only)
 */
static rsRetVal getTrustedExe(struct ucred *cred, uchar *buf, size_t lenBuf, int *lenProp) {
    int lenRead;
    char namebuf[1024];
    DEFiRet;

    if (snprintf(namebuf, sizeof(namebuf), "/proc/%lu/exe", (long unsigned)cred->pid) >= (int)sizeof(namebuf)) {
        ABORT_FINALIZE(RS_RET_ERR);
    }

    if ((lenRead = readlink(namebuf, (char *)buf, lenBuf - 1)) == -1) {
        DBGPRINTF("error reading link '%s'\n", namebuf);
        ABORT_FINALIZE(RS_RET_ERR);
    }

    buf[lenRead] = '\0';
    *lenProp = lenRead;

finalize_it:
    RETiRet;
}


/* copy a trusted property in escaped mode. That is, the property can contain
 * any character and so it must be properly quoted AND escaped.
 * It is assumed the output buffer is large enough. Returns the number of
 * characters added.
 */
static size_t copyescaped(uchar *dstbuf, const uchar *inbuf, const int inlen) {
    static const uchar hex[] = "0123456789abcdef";
    int iDst, iSrc;

    *dstbuf = '"';
    for (iDst = 1, iSrc = 0; iSrc < inlen; ++iSrc) {
        if (inbuf[iSrc] == '"' || inbuf[iSrc] == '\\') {
            dstbuf[iDst++] = '\\';
            dstbuf[iDst++] = inbuf[iSrc];
        } else if (iscntrl((unsigned char)inbuf[iSrc]) ||
                   (inbuf[iSrc] > 127 && glbl.GetParserEscape8BitCharactersOnReceive(runConf))) {
            dstbuf[iDst++] = '\\';
            dstbuf[iDst++] = 'x';
            dstbuf[iDst++] = hex[inbuf[iSrc] >> 4];
            dstbuf[iDst++] = hex[inbuf[iSrc] & 0x0f];
        } else {
            dstbuf[iDst++] = inbuf[iSrc];
        }
    }
    dstbuf[iDst++] = '"';
    return (size_t)iDst;
}


static size_t escapedLen(const uchar *inbuf, const int inlen) {
    size_t len = 2; /* surrounding quotes */

    for (int i = 0; i < inlen; ++i) {
        if (inbuf[i] == '"' || inbuf[i] == '\\') {
            len += 2;
        } else if (iscntrl((unsigned char)inbuf[i]) ||
                   (inbuf[i] > 127 && glbl.GetParserEscape8BitCharactersOnReceive(runConf))) {
            len += 4; /* \xNN */
        } else {
            ++len;
        }
    }
    return len;
}


static rsRetVal set_socket_payload(
    smsg_t *msg, const uchar *wire, size_t length, struct ucred *cred, int augment, int structured) {
    if (length >= INT_MAX) return RS_RET_OVERSIZE_MSG;
    if (cred == NULL || !augment) {
        MsgSetRawMsg(msg, (const char *)wire, length);
        return RS_RET_OK;
    }

    struct {
        const char *proc;
        const char *json;
        const char *plain;
        uchar bytes[1024];
        int present;
        int length;
        size_t escaped_length;
    } props[] = {
        {.proc = "comm", .json = "appname", .plain = " _COMM="},
        {.json = "exe", .plain = " _EXE="},
        {.proc = "cmdline", .json = "cmd", .plain = " _CMDLINE="},
    };

    for (size_t i = 0; i < sizeof(props) / sizeof(props[0]); ++i) {
        const size_t field_cap = sizeof(props[i].bytes);
        int actual = 0;
        const rsRetVal status = props[i].proc != NULL
                                    ? getTrustedProp(cred, props[i].proc, props[i].bytes, field_cap, &actual)
                                    : getTrustedExe(cred, props[i].bytes, field_cap, &actual);
        if (status == RS_RET_OK && actual >= 0 && (size_t)actual < field_cap) {
            props[i].present = 1;
            props[i].length = actual;
            props[i].bytes[actual] = '\0';
        }
    }

    if (structured) {
        const char *const keys[] = {"pid", "uid", "gid"};
        const int ids[] = {(int)cred->pid, (int)cred->uid, (int)cred->gid};
        struct json_object *const properties = json_object_new_object();
        if (properties == NULL) return RS_RET_OUT_OF_MEMORY;

        for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) {
            struct json_object *const value = json_object_new_int(ids[i]);
            if (value == NULL) {
                json_object_put(properties);
                return RS_RET_OUT_OF_MEMORY;
            }
            json_object_object_add(properties, keys[i], value);
        }
        for (size_t i = 0; i < sizeof(props) / sizeof(props[0]); ++i) {
            if (!props[i].present) continue;
            struct json_object *const value = json_object_new_string((const char *)props[i].bytes);
            if (value == NULL) {
                json_object_put(properties);
                return RS_RET_OUT_OF_MEMORY;
            }
            json_object_object_add(properties, props[i].json, value);
        }

        MsgSetRawMsg(msg, (const char *)wire, length);
        /* The message API takes ownership at the message JSON root. */
        return msgAddJSON(msg, UCHAR_CONSTANT("!"), properties, 0, 0);
    }

    char identity[128];
    const int identity_length = snprintf(identity, sizeof(identity), " @[_PID=%ju _UID=%ju _GID=%ju",
                                         (uintmax_t)cred->pid, (uintmax_t)cred->uid, (uintmax_t)cred->gid);
    if (identity_length < 0 || (size_t)identity_length >= sizeof(identity)) return RS_RET_ERR;

    const int limit = glbl.GetMaxLine(runConf);
    size_t suffix_length = (size_t)identity_length + 1; /* Closing bracket. */
    if (limit <= 0 || suffix_length + 4 >= (size_t)limit) {
        /* only touched by the single imuxsock input thread */
        static int bReported = 0;
        if (!bReported) {
            bReported = 1;
            LogError(0, RS_RET_OVERSIZE_MSG,
                     "imuxsock: maxMessageSize %d is too small for the annotation; "
                     "annotated messages are dropped (reported once)",
                     limit);
        }
        return RS_RET_OVERSIZE_MSG;
    }
    for (size_t i = 0; i < sizeof(props) / sizeof(props[0]); ++i) {
        if (!props[i].present) continue;
        props[i].escaped_length = escapedLen(props[i].bytes, props[i].length);
        const size_t field_size = strlen(props[i].plain) + props[i].escaped_length;
        if (suffix_length + field_size + 4 >= (size_t)limit) {
            props[i].present = 0;
            continue;
        }
        suffix_length += field_size;
    }

    /* Sanitize the sender portion first so expansion cannot displace
     * the final annotation. All suffix fields are already escaped. */
    MsgSetRawMsg(msg, (const char *)wire, length);
    const rsRetVal status = parser.SanitizeMsg(msg);
    if (status != RS_RET_OK) return status;
    wire = msg->pszRawMsg;
    length = msg->iLenRawMsg;
    if (length > (size_t)limit - suffix_length) length = (size_t)limit - suffix_length;

    const size_t total = length + suffix_length;
    uchar local[8192];
    uchar *const payload = total <= sizeof(local) ? local : malloc(total);
    if (payload == NULL) return RS_RET_OUT_OF_MEMORY;

    memcpy(payload, wire, length);
    uchar *cursor = payload + length;
    memcpy(cursor, identity, (size_t)identity_length);
    cursor += identity_length;
    for (size_t i = 0; i < sizeof(props) / sizeof(props[0]); ++i) {
        if (!props[i].present) continue;
        const size_t prefix_length = strlen(props[i].plain);
        memcpy(cursor, props[i].plain, prefix_length);
        cursor += prefix_length;
        copyescaped(cursor, props[i].bytes, props[i].length);
        cursor += props[i].escaped_length;
    }
    *cursor = ']';
    MsgSetRawMsg(msg, (const char *)payload, total);
    if (payload != local) free(payload);
    return RS_RET_OK;
}

static void consume_socket_timestamp(smsg_t *msg,
                                     const struct syslogTime *arrival,
                                     int ignore_date,
                                     int have_kernel_time,
                                     uchar **cursor,
                                     int *remaining) {
    uchar *const start = *cursor;
    uchar *end = start;
    int tail = *remaining;
    struct syslogTime parsed = msg->tTIMESTAMP;
    if (datetime.ParseTIMESTAMP3339(&parsed, &end, &tail) != RS_RET_OK) {
        end = start;
        tail = *remaining;
        parsed = msg->tTIMESTAMP;
        if (datetime.ParseTIMESTAMP3164(&parsed, &end, &tail, NO_PARSE3164_TZSTRING, NO_PERMIT_YEAR_AFTER_TIME) !=
            RS_RET_OK)
            return;
    }

    if (have_kernel_time && end - start == 16) {
        struct syslogTime kernel_time = *arrival;
        datetime.formatTimestamp3164(&kernel_time, (char *)start, 0);
        start[15] = ' ';
    } else if (!ignore_date && !have_kernel_time) {
        msg->tTIMESTAMP = parsed;
    }
    *cursor = end;
    *remaining = tail;
}

/* submit received message to the queue engine
 * We now parse the message according to expected format so that we
 * can also mangle it if necessary.
 */
static rsRetVal SubmitMsg(uchar *pRcv, int lenRcv, lstn_t *pLstn, struct ucred *cred, struct timeval *ts) {
    smsg_t *pMsg = NULL;
    int lenMsg;
    int offs;
    int priDigitCount;
    int i;
    uchar *parse;
    syslog_pri_t pri;
    sbool priValid;
    uchar bufParseTAG[CONF_TAG_MAXSIZE];
    struct syslogTime st;
    time_t tt;
    ratelimit_t *ratelimiter = NULL;
    DEFiRet;

    if (pLstn->bDiscardOwnMsgs && cred != NULL && cred->pid == glblGetOurPid()) {
        DBGPRINTF("imuxsock: discarding message from our own pid\n");
        FINALIZE;
    }

    /* TODO: handle format errors?? */
    /* we need to parse the pri first, because we need the severity for
     * rate-limiting as well.
     */
    parse = pRcv;
    lenMsg = lenRcv;
    offs = 1; /* '<' */

    parse++;
    pri = 0;
    priDigitCount = 0;
    while (offs < lenMsg && isdigit(*parse)) {
        if (priDigitCount < 3) pri = pri * 10 + *parse - '0';
        ++parse;
        ++offs;
        ++priDigitCount;
    }
    priValid = lenRcv >= 3 && pRcv[0] == '<' && priDigitCount >= 1 && priDigitCount <= 3 && offs < lenMsg &&
               *parse == '>' && pri <= LOG_MAXPRI;
    if (!priValid) {
        pri = LOG_PRI_INVLD;
    }

    ratelimiter = find_socket_ratelimiter(pLstn, cred);

    if (ts == NULL) {
        datetime.getCurrTime(&st, &tt, TIME_IN_LOCALTIME);
    } else {
        datetime.timeval2syslogTime(ts, &st, TIME_IN_LOCALTIME);
        tt = ts->tv_sec;
    }

#if 0  // TODO: think about stats counters (or wait for request...?)
	if(ratelimiter != NULL && !withinRatelimit(ratelimiter, tt, cred->pid)) {
		STATSCOUNTER_INC(ctrLostRatelimit, mutCtrLostRatelimit);
		FINALIZE;
	}
#endif

    /* we now create our own message object and submit it to the queue */
    CHKiRet(msgConstructWithTime(&pMsg, &st, tt));

    CHKiRet(set_socket_payload(pMsg, pRcv, lenRcv, cred, pLstn->bAnnotate, pLstn->bParseTrusted));

    MsgSetFlowControlType(pMsg, pLstn->flowCtl);
    MsgSetInputName(pMsg, pInputName);
    if (pLstn->bParseHost) {
        pMsg->msgFlags = pLstn->flags | PARSE_HOSTNAME;
    } else {
        pMsg->msgFlags = pLstn->flags;
    }

    /* The socket payload is already assembled, including local annotations. */
    pMsg->msgFlags |= NO_LEGACY_Z_DECOMPRESS;

    if (pLstn->bUseSpecialParser) {
        /* this is the legacy "log socket" parser which was written on the assumption
         * that the log socket format would be fixed. While many folks said so, it
         * seems to be different in practice, and this is why we now have choices...
         * rgerhards, 2015-03-03
         */
        CHKiRet(parser.SanitizeMsg(pMsg));
        /* Sanitizing may shorten the raw message. Never reuse a PRI cursor
         * outside the current representation. */
        if (offs >= pMsg->iLenRawMsg) {
            pMsg->msgFlags |= NEEDS_PARSING;
            goto submit;
        }
        lenMsg = pMsg->iLenRawMsg - offs;
        parse = pMsg->pszRawMsg + offs;
        msgSetPRI(pMsg, pri);
        MsgSetAfterPRIOffs(pMsg, priValid ? offs + 1 : 0);

        parse++;
        lenMsg--; /* '>' */
        consume_socket_timestamp(pMsg, &st, pLstn->flags & IGNDATE, ts != NULL, &parse, &lenMsg);

        /* pull tag */

        i = 0;
        while (lenMsg > 0 && *parse != ' ' && i < CONF_TAG_MAXSIZE - 1) {
            bufParseTAG[i++] = *parse++;
            --lenMsg;
        }
        bufParseTAG[i] = '\0'; /* terminate string */
        if (pLstn->bWritePid) fixPID(bufParseTAG, &i, cred);
        MsgSetTAG(pMsg, bufParseTAG, i);
        MsgSetMSGoffs(pMsg, pMsg->iLenRawMsg - lenMsg);
    } else { /* we are configured to use regular parser chain */
        pMsg->msgFlags |= NEEDS_PARSING;
    }

submit:
    MsgSetRcvFrom(pMsg, pLstn->hostName == NULL ? glbl.GetLocalHostNameProp() : pLstn->hostName);
    CHKiRet(MsgSetRcvFromIP(pMsg, pLocalHostIP));
    MsgSetRuleset(pMsg, pLstn->pRuleset);
    /* The limiter can release the message on submission errors too. Only
     * failures before handoff may release it here. */
    iRet = ratelimitAddMsg(ratelimiter, NULL, pMsg);
    pMsg = NULL;
    if (iRet == RS_RET_OK) {
        STATSCOUNTER_INC(ctrSubmit, mutCtrSubmit);
    } else if (iRet == RS_RET_DISCARDMSG) {
        STATSCOUNTER_INC(ctrLostRatelimit, mutCtrLostRatelimit);
    }
finalize_it:
    if (pMsg != NULL) msgDestruct(&pMsg);
    RETiRet;
}


static rsRetVal readSocket(lstn_t *listener) {
    const int max_line = glbl.GetMaxLine(runConf);
    if (max_line < 0) return RS_RET_ERR;

    const size_t capacity = (size_t)max_line + 1;
    uchar local[8193];
    uchar *const wire = capacity <= sizeof(local) ? local : malloc(capacity);
    if (wire == NULL) return RS_RET_OUT_OF_MEMORY;

    struct iovec vec = {.iov_base = wire, .iov_len = (size_t)max_line};
    struct msghdr packet = {.msg_iov = &vec, .msg_iovlen = 1};
#if defined(_AIX) && !defined(MSG_DONTWAIT)
    int flags = MSG_NONBLOCK;
#else
    int flags = MSG_DONTWAIT;
#endif

    struct ucred *cred = NULL;
    struct timeval *timestamp = NULL;
#ifdef HAVE_SCM_CREDENTIALS
    union {
        struct cmsghdr align;
        unsigned char bytes[128];
    } control;
    struct ucred received_cred;
    #ifdef HAVE_SO_TIMESTAMP
    struct timeval received_timestamp;
    #endif
    if (listener->bUseCreds) {
        packet.msg_control = control.bytes;
        packet.msg_controllen = sizeof(control.bytes);
    #ifdef MSG_CMSG_CLOEXEC
        flags |= MSG_CMSG_CLOEXEC;
    #endif
    }
#endif

    rsRetVal result = RS_RET_OK;
    const ssize_t received = recvmsg(listener->fd, &packet, flags);
    if (received < 0) {
        const int error = errno;
        if (error != EINTR && error != EAGAIN && error != EWOULDBLOCK)
            LogError(error, NO_ERRCODE, "imuxsock: recvfrom UNIX");
        goto done;
    }

#ifdef HAVE_SCM_CREDENTIALS
    if (packet.msg_controllen > sizeof(control.bytes)) packet.msg_controllen = sizeof(control.bytes);
    /* Even with MSG_CTRUNC, the control buffer can contain complete messages. */
    for (struct cmsghdr *header = listener->bUseCreds ? CMSG_FIRSTHDR(&packet) : NULL; header != NULL;
         header = CMSG_NXTHDR(&packet, header)) {
        const size_t start = (size_t)((unsigned char *)header - control.bytes);
        if (start > packet.msg_controllen || packet.msg_controllen - start < sizeof(*header)) break;
        const size_t remaining = packet.msg_controllen - start;
        if (header->cmsg_len < CMSG_LEN(0) || header->cmsg_len > remaining) break;
        if (header->cmsg_level != SOL_SOCKET) continue;

        const unsigned char *const data = CMSG_DATA(header);
        const size_t size = header->cmsg_len - CMSG_LEN(0);
        switch (header->cmsg_type) {
    #ifdef SCM_RIGHTS
            case SCM_RIGHTS:
                for (size_t i = 0; i < size / sizeof(int); ++i) {
                    int fd;
                    memcpy(&fd, data + i * sizeof(fd), sizeof(fd));
                    if (fd >= 0) close(fd);
                }
                break;
    #endif
            case SCM_CREDENTIALS:
                if (size >= sizeof(received_cred)) {
                    memcpy(&received_cred, data, sizeof(received_cred));
                    cred = &received_cred;
                }
                break;
    #ifdef HAVE_SO_TIMESTAMP
            case SO_TIMESTAMP:
                if (listener->bUseSysTimeStamp && size >= sizeof(received_timestamp)) {
                    memcpy(&received_timestamp, data, sizeof(received_timestamp));
                    timestamp = &received_timestamp;
                }
                break;
    #endif
            default:
                break;
        }
    }
#endif

    if (received > 0) {
        const size_t copied = (size_t)received < vec.iov_len ? (size_t)received : vec.iov_len;
        wire[copied] = '\0';
        result = SubmitMsg(wire, (int)copied, listener, cred, timestamp);
    }

done:
    if (wire != local) free(wire);
    return result;
}

/* activate current listeners */
static rsRetVal activateListeners(void) {
    int actSocks;
    int failedSocks;
    int i;
    DEFiRet;

    if (!startIndexUxLocalSockets) {
        /* first apply some config settings */
        listeners[0].sockName = UCHAR_CONSTANT(_PATH_LOG);
        if (runModConf->pLogSockName != NULL) {
            listeners[0].sockName = runModConf->pLogSockName;
        }
#ifdef HAVE_LIBSYSTEMD
        else if (journal_syslog_socket_usable()) {
            listeners[0].sockName = (uchar *)JOURNAL_SYSLOG_SOCKET;
        }
#endif
        listeners[0].ht = NULL;
        if (runModConf->ratelimitIntervalSysSock > 0) {
            if ((listeners[0].ht = create_hashtable(100, hash_from_key_fn, key_equals_fn,
                                                    (void (*)(void *))ratelimitDestruct)) == NULL) {
                /* in this case, we simply turn of rate-limiting */
                LogError(0, NO_ERRCODE,
                         "imuxsock: turning off rate limiting because "
                         "we could not create hash table\n");
                runModConf->ratelimitIntervalSysSock = 0;
            }
        }
        listeners[0].pRuleset = NULL;
        listeners[0].hostName = NULL;
        listeners[0].bParseHost = 0;
        listeners[0].bCreatePath = 0;
        listeners[0].ratelimitInterval = runModConf->ratelimitIntervalSysSock;
        listeners[0].ratelimitBurst = runModConf->ratelimitBurstSysSock;
        listeners[0].ratelimitSev = runModConf->ratelimitSeveritySysSock;
        listeners[0].bUseCreds =
            (runModConf->bWritePidSysSock || runModConf->ratelimitIntervalSysSock > 0 || runModConf->bAnnotateSysSock ||
             runModConf->bDiscardOwnMsgs || runModConf->bUseSysTimeStamp)
                ? 1
                : 0;
        listeners[0].bWritePid = runModConf->bWritePidSysSock;
        listeners[0].bAnnotate = runModConf->bAnnotateSysSock;
        listeners[0].bParseTrusted = runModConf->bParseTrusted;
        listeners[0].bParseHost = runModConf->bParseHost;
        listeners[0].bUseSpecialParser = runModConf->bUseSpecialParser;
        listeners[0].bDiscardOwnMsgs = runModConf->bDiscardOwnMsgs;
        listeners[0].bUnlink = runModConf->bUnlink;
        listeners[0].bUseSysTimeStamp = runModConf->bUseSysTimeStamp;
        listeners[0].flags = runModConf->bIgnoreTimestamp ? IGNDATE : NOFLAG;
        listeners[0].flowCtl = runModConf->bUseFlowCtl ? eFLOWCTL_LIGHT_DELAY : eFLOWCTL_NO_DELAY;
        if (runModConf->pszRatelimitNameSysSock != NULL) {
            CHKiRet(ratelimitNewFromConfig(&listeners[0].dflt_ratelimiter, runModConf->pConf,
                                           (char *)runModConf->pszRatelimitNameSysSock, "imuxsock", NULL));
        } else {
            CHKiRet(ratelimitNew(&listeners[0].dflt_ratelimiter, "imuxsock", NULL));
            ratelimitSetLinuxLike(listeners[0].dflt_ratelimiter, listeners[0].ratelimitInterval,
                                  listeners[0].ratelimitBurst);
            ratelimitSetSeverity(listeners[0].dflt_ratelimiter, listeners[0].ratelimitSev);
        }
    }

#ifdef HAVE_LIBSYSTEMD
    CHKiRet(init_systemd_sockets());
#endif

    /* initialize and return if will run or not */
    actSocks = 0;
    failedSocks = 0;
    for (i = startIndexUxLocalSockets; i < nfd; i++) {
        if (openLogSocket(&(listeners[i])) == RS_RET_OK) {
            ++actSocks;
            DBGPRINTF("imuxsock: Opened UNIX socket '%s' (fd %d).\n", listeners[i].sockName, listeners[i].fd);
        } else {
            ++failedSocks;
        }
    }

    if (failedSocks != 0 && runConf->globals.bRequireAllInputs) ABORT_FINALIZE(RS_RET_ERR_CRE_AFUX);

    if (actSocks == 0) {
        LogError(0, RS_RET_ERR,
                 "imuxsock does not run because we could not "
                 "acquire any socket\n");
        ABORT_FINALIZE(RS_RET_ERR);
    }

finalize_it:
    if (iRet != RS_RET_OK && runConf->globals.bRequireAllInputs && listeners != NULL) {
        for (i = startIndexUxLocalSockets; i < nfd; ++i) {
            if (listeners[i].fd == -1) continue;
            if (listeners[i].created_here && listeners[i].sockName != NULL) {
                unlinkSocketPath(listeners[i].sockName);
                listeners[i].created_here = 0;
            }
            close(listeners[i].fd);
            listeners[i].fd = -1;
        }
    }
    RETiRet;
}


BEGINbeginCnfLoad
    CODESTARTbeginCnfLoad;
    loadModConf = pModConf;
    pModConf->pConf = pConf;
    /* init our settings */
    pModConf->pLogSockName = NULL;
    pModConf->bOmitLocalLogging = 0;
    pModConf->bIgnoreTimestamp = 1;
    pModConf->bUseFlowCtl = 0;
    pModConf->bUseSysTimeStamp = 1;
    pModConf->bWritePidSysSock = 0;
    pModConf->bAnnotateSysSock = 0;
    pModConf->bParseTrusted = 0;
    pModConf->bParseHost = UNSET;
    pModConf->bUseSpecialParser = DFLT_bUseSpecialParser;
    /* if we do not process internal messages, we will see messages
     * from ourselves, and so we need to permit this.
     */
    pModConf->bDiscardOwnMsgs = pConf->globals.bProcessInternalMessages;
    pModConf->bUnlink = 1;
    pModConf->ratelimitIntervalSysSock = -1;
    pModConf->ratelimitBurstSysSock = -1;
    pModConf->ratelimitSeveritySysSock = DFLT_ratelimitSeverity;
    pModConf->pszRatelimitNameSysSock = NULL;
    bLegacyCnfModGlobalsPermitted = 1;
    /* reset legacy config vars */
    resetConfigVariables(NULL, NULL);
ENDbeginCnfLoad


BEGINsetModCnf
    struct cnfparamvals *pvals = NULL;
    int i;
    int bSysSockSevSet = 0;
    CODESTARTsetModCnf;
    pvals = nvlstGetParams(lst, &modpblk, NULL);
    if (pvals == NULL) {
        LogError(0, RS_RET_MISSING_CNFPARAMS,
                 "error processing module "
                 "config parameters [module(...)]");
        ABORT_FINALIZE(RS_RET_MISSING_CNFPARAMS);
    }

    if (Debug) {
        dbgprintf("module (global) param blk for imuxsock:\n");
        cnfparamsPrint(&modpblk, pvals);
    }

    for (i = 0; i < modpblk.nParams; ++i) {
        if (!pvals[i].bUsed) continue;
        if (!strcmp(modpblk.descr[i].name, "syssock.use")) {
            loadModConf->bOmitLocalLogging = ((int)pvals[i].val.d.n) ? 0 : 1;
        } else if (!strcmp(modpblk.descr[i].name, "syssock.name")) {
            CHKmalloc(loadModConf->pLogSockName = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(modpblk.descr[i].name, "syssock.ignoretimestamp")) {
            loadModConf->bIgnoreTimestamp = (int)pvals[i].val.d.n;
        } else if (!strcmp(modpblk.descr[i].name, "syssock.ignoreownmessages")) {
            loadModConf->bDiscardOwnMsgs = (int)pvals[i].val.d.n;
        } else if (!strcmp(modpblk.descr[i].name, "syssock.unlink")) {
            loadModConf->bUnlink = (int)pvals[i].val.d.n;
        } else if (!strcmp(modpblk.descr[i].name, "syssock.flowcontrol")) {
            loadModConf->bUseFlowCtl = (int)pvals[i].val.d.n;
        } else if (!strcmp(modpblk.descr[i].name, "syssock.usesystimestamp")) {
            loadModConf->bUseSysTimeStamp = (int)pvals[i].val.d.n;
        } else if (!strcmp(modpblk.descr[i].name, "syssock.annotate")) {
            loadModConf->bAnnotateSysSock = (int)pvals[i].val.d.n;
        } else if (!strcmp(modpblk.descr[i].name, "syssock.parsetrusted")) {
            loadModConf->bParseTrusted = (int)pvals[i].val.d.n;
        } else if (!strcmp(modpblk.descr[i].name, "syssock.parsehostname")) {
            loadModConf->bParseHost = (int)pvals[i].val.d.n;
        } else if (!strcmp(modpblk.descr[i].name, "syssock.usespecialparser")) {
            loadModConf->bUseSpecialParser = (int)pvals[i].val.d.n;
        } else if (!strcmp(modpblk.descr[i].name, "syssock.usepidfromsystem")) {
            loadModConf->bWritePidSysSock = (int)pvals[i].val.d.n;
        } else if (!strcmp(modpblk.descr[i].name, "syssock.ratelimit.interval")) {
            loadModConf->ratelimitIntervalSysSock = (int)pvals[i].val.d.n;
        } else if (!strcmp(modpblk.descr[i].name, "syssock.ratelimit.burst")) {
            loadModConf->ratelimitBurstSysSock = (int)pvals[i].val.d.n;
        } else if (!strcmp(modpblk.descr[i].name, "syssock.ratelimit.severity")) {
            loadModConf->ratelimitSeveritySysSock = (int)pvals[i].val.d.n;
            bSysSockSevSet = 1;
        } else if (!strcmp(modpblk.descr[i].name, "syssock.ratelimit.name")) {
            CHKmalloc(loadModConf->pszRatelimitNameSysSock = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else {
            dbgprintf(
                "imuxsock: program error, non-handled "
                "param '%s' in beginCnfLoad\n",
                modpblk.descr[i].name);
        }
    }

    if (loadModConf->pszRatelimitNameSysSock != NULL) {
        if (loadModConf->ratelimitIntervalSysSock != -1 || loadModConf->ratelimitBurstSysSock != -1) {
            LogError(0, RS_RET_INVALID_PARAMS,
                     "imuxsock: syssock.ratelimit.name is mutually exclusive with "
                     "syssock.ratelimit.interval and syssock.ratelimit.burst - using syssock.ratelimit.name");
        }
        /* a warning, not an error: up to 8.2612 this combination was accepted */
        if (bSysSockSevSet) {
            LogMsg(0, RS_RET_INVALID_PARAMS, LOG_WARNING,
                   "imuxsock: syssock.ratelimit.severity is ignored, because syssock.ratelimit.name "
                   "is set - set the severity in the ratelimit() object");
        }
    } else {
        if (loadModConf->ratelimitIntervalSysSock == -1) loadModConf->ratelimitIntervalSysSock = DFLT_ratelimitInterval;
        if (loadModConf->ratelimitBurstSysSock == -1) loadModConf->ratelimitBurstSysSock = DFLT_ratelimitBurst;
    }

    /* disable legacy module-global config directives */
    bLegacyCnfModGlobalsPermitted = 0;
    loadModConf->configSetViaV2Method = 1;

finalize_it:
    if (pvals != NULL) cnfparamvalsDestruct(pvals, &modpblk);
ENDsetModCnf


BEGINnewInpInst
    struct cnfparamvals *pvals;
    instanceConf_t *inst;
    int haveSocketParam;
    int i;
    int bSevSet = 0;
    CODESTARTnewInpInst;
    DBGPRINTF("newInpInst (imuxsock)\n");

    pvals = nvlstGetParams(lst, &inppblk, NULL);
    if (pvals == NULL) {
        LogError(0, RS_RET_MISSING_CNFPARAMS, "imuxsock: required parameter are missing\n");
        ABORT_FINALIZE(RS_RET_MISSING_CNFPARAMS);
    }

    if (Debug) {
        dbgprintf("input param blk in imuxsock:\n");
        cnfparamsPrint(&inppblk, pvals);
    }

    haveSocketParam = 0;
    for (i = 0; i < inppblk.nParams; ++i) {
        if (!strcmp(inppblk.descr[i].name, "socket") && pvals[i].bUsed) {
            haveSocketParam = 1;
            break;
        }
    }
    if (!haveSocketParam) {
        LogError(0, RS_RET_MISSING_CNFPARAMS,
                 "imuxsock: input(type=\"imuxsock\") defines an additional UNIX socket; "
                 "set Socket=\"...\" for that input, or configure the system log socket "
                 "with module-level SysSock.* parameters");
        ABORT_FINALIZE(RS_RET_MISSING_CNFPARAMS);
    }

    CHKiRet(createInstance(&inst));

    for (i = 0; i < inppblk.nParams; ++i) {
        if (!pvals[i].bUsed) continue;
        if (!strcmp(inppblk.descr[i].name, "socket")) {
            CHKmalloc(inst->sockName = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(inppblk.descr[i].name, "createpath")) {
            inst->bCreatePath = (int)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "parsetrusted")) {
            inst->bParseTrusted = (int)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "ignoreownmessages")) {
            inst->bDiscardOwnMsgs = (int)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "unlink")) {
            inst->bUnlink = (int)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "hostname")) {
            CHKmalloc(inst->pLogHostName = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(inppblk.descr[i].name, "ignoretimestamp")) {
            inst->bIgnoreTimestamp = (int)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "flowcontrol")) {
            inst->bUseFlowCtl = (int)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "usesystimestamp")) {
            inst->bUseSysTimeStamp = (int)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "annotate")) {
            inst->bAnnotate = (int)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "usepidfromsystem")) {
            inst->bWritePid = (int)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "parsehostname")) {
            inst->bParseHost = (int)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "usespecialparser")) {
            inst->bUseSpecialParser = (int)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "ruleset")) {
            CHKmalloc(inst->pszBindRuleset = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(inppblk.descr[i].name, "ratelimit.interval")) {
            inst->ratelimitInterval = (int)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "ratelimit.burst")) {
            inst->ratelimitBurst = (int)pvals[i].val.d.n;
        } else if (!strcmp(inppblk.descr[i].name, "ratelimit.severity")) {
            inst->ratelimitSeverity = (int)pvals[i].val.d.n;
            bSevSet = 1;
        } else if (!strcmp(inppblk.descr[i].name, "ratelimit.name")) {
            CHKmalloc(inst->pszRatelimitName = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else {
            dbgprintf(
                "imuxsock: program error, non-handled "
                "param '%s'\n",
                inppblk.descr[i].name);
        }
    }

    if (inst->pszRatelimitName != NULL) {
        if (inst->ratelimitInterval != -1 || inst->ratelimitBurst != -1) {
            LogError(0, RS_RET_INVALID_PARAMS,
                     "imuxsock: ratelimit.name is mutually exclusive with "
                     "ratelimit.interval and ratelimit.burst - using ratelimit.name");
        }
        /* a warning, not an error: up to 8.2612 this combination was accepted */
        if (bSevSet) {
            LogMsg(0, RS_RET_INVALID_PARAMS, LOG_WARNING,
                   "imuxsock: ratelimit.severity is ignored, because ratelimit.name is set - "
                   "set the severity in the ratelimit() object");
        }
    } else {
        if (inst->ratelimitInterval == -1) inst->ratelimitInterval = DFLT_ratelimitInterval;
        if (inst->ratelimitBurst == -1) inst->ratelimitBurst = DFLT_ratelimitBurst;
    }

    if (inst->bCreatePath && !inst->bUnlink) {
        LogError(0, RS_RET_PARAM_ERROR,
                 "imuxsock: CreatePath=\"on\" cannot be combined with "
                 "Unlink=\"off\" for socket '%s'; use Unlink=\"on\" when "
                 "rsyslog creates/manages the socket path",
                 inst->sockName);
        ABORT_FINALIZE(RS_RET_PARAM_ERROR);
    }

finalize_it:
    CODE_STD_FINALIZERnewInpInst cnfparamvalsDestruct(pvals, &inppblk);
ENDnewInpInst


BEGINendCnfLoad
    CODESTARTendCnfLoad;
    if (!loadModConf->configSetViaV2Method) {
        /* persist module-specific settings from legacy config system */
        /* these are used to initialize the system log socket (listeners[0]) */
        loadModConf->bOmitLocalLogging = cs.bOmitLocalLogging;
        loadModConf->pLogSockName = cs.pLogSockName;
        loadModConf->bIgnoreTimestamp = cs.bIgnoreTimestampSysSock;
        loadModConf->bUseSysTimeStamp = cs.bUseSysTimeStampSysSock;
        loadModConf->bUseFlowCtl = cs.bUseFlowCtlSysSock;
        loadModConf->bAnnotateSysSock = cs.bAnnotateSysSock;
        loadModConf->bWritePidSysSock = cs.bWritePidSysSock;
        loadModConf->bParseTrusted = cs.bParseTrusted;
        loadModConf->ratelimitIntervalSysSock = cs.ratelimitIntervalSysSock;
        loadModConf->ratelimitBurstSysSock = cs.ratelimitBurstSysSock;
        loadModConf->ratelimitSeveritySysSock = cs.ratelimitSeveritySysSock;
    }

    loadModConf = NULL; /* done loading */
    /* free legacy config vars */
    free(cs.pLogHostName);
    cs.pLogSockName = NULL;
    cs.pLogHostName = NULL;
ENDendCnfLoad


/* function to generate error message if framework does not find requested ruleset */
static void std_checkRuleset_genErrMsg(__attribute__((unused)) modConfData_t *modConf, instanceConf_t *inst) {
    LogError(0, NO_ERRCODE,
             "imuxsock: ruleset '%s' for socket %s not found - "
             "using default ruleset instead",
             inst->pszBindRuleset, inst->sockName);
}
BEGINcheckCnf
    instanceConf_t *inst;
    CODESTARTcheckCnf;
    for (inst = pModConf->root; inst != NULL; inst = inst->next) {
        std_checkRuleset(pModConf, inst);
    }
ENDcheckCnf


BEGINactivateCnfPrePrivDrop
    instanceConf_t *inst;
    int nLstn;
    int i;
    CODESTARTactivateCnfPrePrivDrop;
    runModConf = pModConf;
#ifdef OS_SOLARIS
    /* under solaris, we must NEVER process the local log socket, because
     * it is implemented there differently. If we used it, we would actually
     * delete it and render the system partly unusable. So don't do that.
     * rgerhards, 2010-03-26
     */
    startIndexUxLocalSockets = 1;
#else
    startIndexUxLocalSockets = runModConf->bOmitLocalLogging ? 1 : 0;
#endif
    /* we first calculate the number of listeners so that we can
     * appropriately size the listener array. Note that we will
     * always allocate memory for the system log socket.
     */
    nLstn = 0;
    for (inst = runModConf->root; inst != NULL; inst = inst->next) {
        ++nLstn;
    }
    if (nLstn == 0 && startIndexUxLocalSockets != 0) FINALIZE;
    DBGPRINTF("imuxsock: allocating memory for %d listeners\n", nLstn);
    lstn_t *const listeners_new = realloc(listeners, (1 + nLstn) * sizeof(lstn_t));
    CHKmalloc(listeners_new);
    listeners = listeners_new;
    for (i = 0; i <= nLstn; ++i) {
        listeners[i].sockName = NULL;
        listeners[i].fd = -1;
    }
    for (inst = runModConf->root; inst != NULL; inst = inst->next) {
        const rsRetVal localRet = addListner(inst);
        if (runConf->globals.bRequireAllInputs && localRet != RS_RET_OK) ABORT_FINALIZE(localRet);
    }
    CHKiRet(activateListeners());
finalize_it:
ENDactivateCnfPrePrivDrop


BEGINactivateCnf
    CODESTARTactivateCnf;
ENDactivateCnf


BEGINfreeCnf
    instanceConf_t *inst, *del;
    CODESTARTfreeCnf;
    free(pModConf->pLogSockName);
    free(pModConf->pszRatelimitNameSysSock);
    for (inst = pModConf->root; inst != NULL;) {
        free(inst->sockName);
        free(inst->pszBindRuleset);
        free(inst->pLogHostName);
        free(inst->pszRatelimitName);
        del = inst;
        inst = inst->next;
        free(del);
    }
ENDfreeCnf


/* This function is called to gather input. */
BEGINrunInput
    int nfds;
    int i;
    CODESTARTrunInput;
    struct pollfd *pollfds = NULL;
    if (startIndexUxLocalSockets >= nfd) FINALIZE;
    CHKmalloc(pollfds = calloc(nfd, sizeof(*pollfds)));
    if (startIndexUxLocalSockets == 1) {
        pollfds[0].fd = -1;
    }
    for (i = startIndexUxLocalSockets; i < nfd; i++) {
        pollfds[i].fd = listeners[i].fd;
        pollfds[i].events = POLLIN;
    }

    /* this is an endless loop - it is terminated when the thread is
     * signalled to do so.
     */
    while (1) {
        DBGPRINTF("--------imuxsock calling poll() on %d fds\n", nfd);

        nfds = poll(pollfds, nfd, -1);
        if (glbl.GetGlobalInputTermState() == 1) break; /* terminate input! */

        if (nfds < 0) {
            if (errno == EINTR) {
                DBGPRINTF("imuxsock: EINTR occurred\n");
            } else {
                LogMsg(errno, RS_RET_POLL_ERR, LOG_WARNING,
                       "imuxsock: poll "
                       "system call failed, may cause further troubles");
            }
            nfds = 0;
        }

        for (i = startIndexUxLocalSockets; i < nfd && nfds > 0; i++) {
            if (glbl.GetGlobalInputTermState() == 1) ABORT_FINALIZE(RS_RET_FORCE_TERM); /* terminate input! */
            if (pollfds[i].revents & (POLLIN | POLLERR)) {
                /* on POLLERR, recvmsg() reports and clears the pending error */
                readSocket(&(listeners[i]));
                --nfds; /* indicate we have processed one */
            } else if (pollfds[i].revents & (POLLHUP | POLLNVAL)) {
                /* such a socket would make poll() return immediately forever */
                LogError(0, RS_RET_POLL_ERR, "imuxsock: socket '%s' is no longer usable, stop listening on it",
                         listeners[i].sockName);
                if (pollfds[i].revents & POLLNVAL) {
                    /* the fd is no longer ours; afterRun must not close it */
                    listeners[i].fd = -1;
                }
                pollfds[i].fd = -1; /* poll() ignores negative fds */
                --nfds;
            }
        }
    }

finalize_it:
    free(pollfds);
ENDrunInput


BEGINwillRun
    CODESTARTwillRun;
ENDwillRun


BEGINafterRun
    int i;
    CODESTARTafterRun;

    /* Close the UNIX sockets. Sockets that systemd passed in belong to systemd
     * and stay open, so that a later restart of the input finds them again. */
    for (i = startIndexUxLocalSockets; i < nfd; i++)
        if (listeners[i].fd != -1 && !is_systemd_fd(listeners[i].fd)) close(listeners[i].fd);

    /* remove the socket files we created ourselves */
    for (i = startIndexUxLocalSockets; i < nfd; i++)
        if (listeners[i].sockName && listeners[i].fd != -1) {
            /* A socket that systemd passed in belongs to systemd. Leave the
             * socket file alone, so that a restart gets the same socket again.
             */
            if (is_systemd_fd(listeners[i].fd)) continue;

            if (listeners[i].bUnlink) {
                DBGPRINTF("imuxsock: unlinking unix socket file[%d] %s\n", i, listeners[i].sockName);
                unlinkSocketPath(listeners[i].sockName);
            }
        }

    discardLogSockets();
    nfd = 1;
ENDafterRun


BEGINmodExit
    CODESTARTmodExit;
    free(listeners);
    if (pInputName != NULL) prop.Destruct(&pInputName);

    statsobj.Destruct(&modStats);

    objRelease(parser, CORE_COMPONENT);
    objRelease(glbl, CORE_COMPONENT);
    objRelease(prop, CORE_COMPONENT);
    objRelease(statsobj, CORE_COMPONENT);
    objRelease(datetime, CORE_COMPONENT);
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

static rsRetVal resetConfigVariables(uchar __attribute__((unused)) * pp, void __attribute__((unused)) * pVal) {
    free(cs.pLogSockName);
    cs.pLogSockName = NULL;
    free(cs.pLogHostName);
    cs.bOmitLocalLogging = 0;
    cs.pLogHostName = NULL;
    cs.bIgnoreTimestamp = 1;
    cs.bIgnoreTimestampSysSock = 1;
    cs.bUseFlowCtl = 0;
    cs.bUseFlowCtlSysSock = 0;
    cs.bUseSysTimeStamp = 1;
    cs.bUseSysTimeStampSysSock = 1;
    cs.bWritePid = 0;
    cs.bWritePidSysSock = 0;
    cs.bAnnotate = 0;
    cs.bAnnotateSysSock = 0;
    cs.bParseTrusted = 0;
    cs.bCreatePath = DFLT_bCreatePath;
    cs.ratelimitInterval = DFLT_ratelimitInterval;
    cs.ratelimitIntervalSysSock = DFLT_ratelimitInterval;
    cs.ratelimitBurst = DFLT_ratelimitBurst;
    cs.ratelimitBurstSysSock = DFLT_ratelimitBurst;
    cs.ratelimitSeverity = DFLT_ratelimitSeverity;
    cs.ratelimitSeveritySysSock = DFLT_ratelimitSeverity;

    return RS_RET_OK;
}


BEGINmodInit()
    CODESTARTmodInit;
    *ipIFVersProvided = CURR_MOD_IF_VERSION; /* we only support the current interface specification */
    CODEmodInit_QueryRegCFSLineHdlr CHKiRet(objUse(glbl, CORE_COMPONENT));
    CHKiRet(objUse(net, CORE_COMPONENT));
    CHKiRet(objUse(prop, CORE_COMPONENT));
    CHKiRet(objUse(statsobj, CORE_COMPONENT));
    CHKiRet(objUse(datetime, CORE_COMPONENT));
    CHKiRet(objUse(parser, CORE_COMPONENT));
    CHKiRet(objUse(ruleset, CORE_COMPONENT));

    DBGPRINTF("imuxsock version %s initializing\n", PACKAGE_VERSION);

    /* init legacy config vars */
    cs.pLogSockName = NULL;
    cs.pLogHostName = NULL; /* host name to use with this socket */

    /* we need to create the inputName property (only once during our lifetime) */
    CHKiRet(prop.Construct(&pInputName));
    CHKiRet(prop.SetString(pInputName, UCHAR_CONSTANT("imuxsock"), sizeof("imuxsock") - 1));
    CHKiRet(prop.ConstructFinalize(pInputName));

    /* right now, glbl does not permit per-instance IP address notation. As long as this
     * is the case, it is OK to query the HostIP once here at this location. HOWEVER, the
     * whole concept is not 100% clean and needs to be addressed on a higher layer.
     * TODO / rgerhards, 2012-04-11
     */
    pLocalHostIP = glbl.GetLocalHostIP();

    /* register config file handlers */
    CHKiRet(omsdRegCFSLineHdlr((uchar *)"inputunixlistensocketignoremsgtimestamp", 0, eCmdHdlrBinary, NULL,
                               &cs.bIgnoreTimestamp, STD_LOADABLE_MODULE_ID));
    CHKiRet(omsdRegCFSLineHdlr((uchar *)"inputunixlistensockethostname", 0, eCmdHdlrGetWord, NULL, &cs.pLogHostName,
                               STD_LOADABLE_MODULE_ID));
    CHKiRet(omsdRegCFSLineHdlr((uchar *)"inputunixlistensocketflowcontrol", 0, eCmdHdlrBinary, NULL, &cs.bUseFlowCtl,
                               STD_LOADABLE_MODULE_ID));
    CHKiRet(omsdRegCFSLineHdlr((uchar *)"inputunixlistensocketannotate", 0, eCmdHdlrBinary, NULL, &cs.bAnnotate,
                               STD_LOADABLE_MODULE_ID));
    CHKiRet(omsdRegCFSLineHdlr((uchar *)"inputunixlistensocketcreatepath", 0, eCmdHdlrBinary, NULL, &cs.bCreatePath,
                               STD_LOADABLE_MODULE_ID));
    CHKiRet(omsdRegCFSLineHdlr((uchar *)"inputunixlistensocketusesystimestamp", 0, eCmdHdlrBinary, NULL,
                               &cs.bUseSysTimeStamp, STD_LOADABLE_MODULE_ID));
    CHKiRet(omsdRegCFSLineHdlr((uchar *)"addunixlistensocket", 0, eCmdHdlrGetWord, addInstance, NULL,
                               STD_LOADABLE_MODULE_ID));
    CHKiRet(omsdRegCFSLineHdlr((uchar *)"inputunixlistensocketusepidfromsystem", 0, eCmdHdlrBinary, NULL, &cs.bWritePid,
                               STD_LOADABLE_MODULE_ID));
    CHKiRet(omsdRegCFSLineHdlr((uchar *)"imuxsockratelimitinterval", 0, eCmdHdlrInt, NULL, &cs.ratelimitInterval,
                               STD_LOADABLE_MODULE_ID));
    CHKiRet(omsdRegCFSLineHdlr((uchar *)"imuxsockratelimitburst", 0, eCmdHdlrInt, NULL, &cs.ratelimitBurst,
                               STD_LOADABLE_MODULE_ID));
    CHKiRet(omsdRegCFSLineHdlr((uchar *)"imuxsockratelimitseverity", 0, eCmdHdlrInt, NULL, &cs.ratelimitSeverity,
                               STD_LOADABLE_MODULE_ID));
    CHKiRet(omsdRegCFSLineHdlr((uchar *)"resetconfigvariables", 1, eCmdHdlrCustomHandler, resetConfigVariables, NULL,
                               STD_LOADABLE_MODULE_ID));
    /* the following one is a (dirty) trick: the system log socket is not added via
     * an "addUnixListenSocket" config format. As such, it's properties can not be modified
     * via $InputUnixListenSocket*". So we need to add a special directive
     * for that. We should revisit all of that once we have the new config format...
     * rgerhards, 2008-03-06
     */
    CHKiRet(regCfSysLineHdlr2((uchar *)"omitlocallogging", 0, eCmdHdlrBinary, NULL, &cs.bOmitLocalLogging,
                              STD_LOADABLE_MODULE_ID, &bLegacyCnfModGlobalsPermitted));
    CHKiRet(regCfSysLineHdlr2((uchar *)"systemlogsocketname", 0, eCmdHdlrGetWord, NULL, &cs.pLogSockName,
                              STD_LOADABLE_MODULE_ID, &bLegacyCnfModGlobalsPermitted));
    CHKiRet(regCfSysLineHdlr2((uchar *)"systemlogsocketignoremsgtimestamp", 0, eCmdHdlrBinary, NULL,
                              &cs.bIgnoreTimestampSysSock, STD_LOADABLE_MODULE_ID, &bLegacyCnfModGlobalsPermitted));
    CHKiRet(regCfSysLineHdlr2((uchar *)"systemlogsocketflowcontrol", 0, eCmdHdlrBinary, NULL, &cs.bUseFlowCtlSysSock,
                              STD_LOADABLE_MODULE_ID, &bLegacyCnfModGlobalsPermitted));
    CHKiRet(regCfSysLineHdlr2((uchar *)"systemlogusesystimestamp", 0, eCmdHdlrBinary, NULL, &cs.bUseSysTimeStampSysSock,
                              STD_LOADABLE_MODULE_ID, &bLegacyCnfModGlobalsPermitted));
    CHKiRet(regCfSysLineHdlr2((uchar *)"systemlogsocketannotate", 0, eCmdHdlrBinary, NULL, &cs.bAnnotateSysSock,
                              STD_LOADABLE_MODULE_ID, &bLegacyCnfModGlobalsPermitted));
    CHKiRet(regCfSysLineHdlr2((uchar *)"systemlogparsetrusted", 0, eCmdHdlrBinary, NULL, &cs.bParseTrusted,
                              STD_LOADABLE_MODULE_ID, &bLegacyCnfModGlobalsPermitted));
    CHKiRet(regCfSysLineHdlr2((uchar *)"systemlogusepidfromsystem", 0, eCmdHdlrBinary, NULL, &cs.bWritePidSysSock,
                              STD_LOADABLE_MODULE_ID, &bLegacyCnfModGlobalsPermitted));
    CHKiRet(regCfSysLineHdlr2((uchar *)"systemlogratelimitinterval", 0, eCmdHdlrInt, NULL, &cs.ratelimitIntervalSysSock,
                              STD_LOADABLE_MODULE_ID, &bLegacyCnfModGlobalsPermitted));
    CHKiRet(regCfSysLineHdlr2((uchar *)"systemlogratelimitburst", 0, eCmdHdlrInt, NULL, &cs.ratelimitBurstSysSock,
                              STD_LOADABLE_MODULE_ID, &bLegacyCnfModGlobalsPermitted));
    CHKiRet(regCfSysLineHdlr2((uchar *)"systemlogratelimitseverity", 0, eCmdHdlrInt, NULL, &cs.ratelimitSeveritySysSock,
                              STD_LOADABLE_MODULE_ID, &bLegacyCnfModGlobalsPermitted));

    /* support statistics gathering */
    CHKiRet(statsobj.Construct(&modStats));
    CHKiRet(statsobj.SetName(modStats, UCHAR_CONSTANT("imuxsock")));
    CHKiRet(statsobj.SetOrigin(modStats, UCHAR_CONSTANT("imuxsock")));
    STATSCOUNTER_INIT(ctrSubmit, mutCtrSubmit);
    CHKiRet(
        statsobj.AddCounter(modStats, UCHAR_CONSTANT("submitted"), ctrType_IntCtr, CTR_FLAG_RESETTABLE, &ctrSubmit));
    STATSCOUNTER_INIT(ctrLostRatelimit, mutCtrLostRatelimit);
    CHKiRet(statsobj.AddCounter(modStats, UCHAR_CONSTANT("ratelimit.discarded"), ctrType_IntCtr, CTR_FLAG_RESETTABLE,
                                &ctrLostRatelimit));
    STATSCOUNTER_INIT(ctrNumRatelimiters, mutCtrNumRatelimiters);
    CHKiRet(statsobj.AddCounter(modStats, UCHAR_CONSTANT("ratelimit.numratelimiters"), ctrType_IntCtr,
                                CTR_FLAG_RESETTABLE, &ctrNumRatelimiters));
    CHKiRet(statsobj.ConstructFinalize(modStats));

ENDmodInit
