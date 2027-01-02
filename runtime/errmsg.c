/* SPDX-License-Identifier: Apache-2.0 */
/* The errmsg object.
 *
 * Module begun 2008-03-05 by Rainer Gerhards, based on some code
 * from syslogd.c. I converted this module to lgpl and have checked that
 * all contributors agreed to that step.
 * Now moving to ASL 2.0, and contributor checks tell that there is no need
 * to take further case, as the code now boils to be either my own or, a few lines,
 * of the original BSD-licenses sysklogd code. rgerhards, 2012-01-16
 *
 * Copyright 2008-2018 Adiscon GmbH.
 *
 * This file is part of the rsyslog runtime library.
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
#include <stdarg.h>
#include <errno.h>
#include <assert.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>
#include <limits.h>

#include "rsyslog.h"
#include "obj.h"
#include "msg.h"
#include "errmsg.h"
#include "operatingstate.h"
#include "atomic.h"
#include "srUtils.h"
#include "stringbuf.h"
#include "rsconf.h"

/* static data */
#ifndef O_LARGEFILE
    #define O_LARGEFILE 0
#endif

static int bHadErrMsgs; /* indicates if we had error messages since reset of this flag
                         * This is used to abort a run if the config is unclean.
                         */
#ifndef HAVE_ATOMIC_BUILTINS
static DEF_ATOMIC_HELPER_MUT(mutHadErrMsgs) = PTHREAD_MUTEX_INITIALIZER;
    #define MUT_HAD_ERR_MSGS &mutHadErrMsgs
#else
    #define MUT_HAD_ERR_MSGS NULL
#endif

static pthread_mutex_t oversizeMsgLogMut = PTHREAD_MUTEX_INITIALIZER;

/* ------------------------------ methods ------------------------------ */

static rsRetVal oversizeJsonAddStringLen(struct json_object *const json,
                                         const char *const name,
                                         const uchar *const value,
                                         const rs_size_t valueLen) {
    struct json_object *jval = NULL;
    const uchar *const safeValue = (value == NULL) ? (const uchar *)"" : value;
    const size_t safeLen = (valueLen == (rs_size_t)-1) ? strlen((const char *)safeValue) : (size_t)valueLen;
    const int jsonLen = (safeLen > INT_MAX) ? INT_MAX : (int)safeLen;
    DEFiRet;

    CHKmalloc(jval = json_object_new_string_len((const char *)safeValue, jsonLen));
    json_object_object_add(json, name, jval);

finalize_it:
    RETiRet;
}


static rsRetVal oversizeJsonAddProp(struct json_object *const json,
                                    smsg_t *const pMsg,
                                    const char *const name,
                                    const propid_t propId,
                                    struct templateEntry *const pTpe) {
    msgPropDescr_t propDescr = {.id = propId, .name = NULL, .nameLen = 0};
    struct syslogTime ttNow;
    uchar *value = NULL;
    rs_size_t valueLen = -1;
    unsigned short mustBeFreed = 0;
    DEFiRet;

    memset(&ttNow, 0, sizeof(ttNow));
    value = MsgGetProp(pMsg, pTpe, &propDescr, &valueLen, &mustBeFreed, &ttNow);
    CHKiRet(oversizeJsonAddStringLen(json, name, value, valueLen));

finalize_it:
    if (mustBeFreed) {
        free(value);
    }
    RETiRet;
}


static rsRetVal oversizeJsonAddMsg(struct json_object *const json, const smsg_t *const pMsg) {
    uchar *msg = (uchar *)"";
    rs_size_t msgLen = 0;

    if (pMsg->pszRawMsg != NULL && pMsg->offMSG >= 0 && pMsg->offMSG <= pMsg->iLenRawMsg && pMsg->iLenMSG > 0 &&
        pMsg->iLenMSG <= pMsg->iLenRawMsg - pMsg->offMSG) {
        msg = pMsg->pszRawMsg + pMsg->offMSG;
        msgLen = pMsg->iLenMSG;
    }

    return oversizeJsonAddStringLen(json, "msg", msg, msgLen);
}


static rsRetVal oversizeJsonFromMsg(struct json_object **const json, const smsg_t *const pMsg) {
    struct templateEntry dateTpe;
    smsg_t *snapshot = NULL;
    uchar *value = NULL;
    int valueLen = 0;
    DEFiRet;

    memset(&dateTpe, 0, sizeof(dateTpe));
    dateTpe.data.field.eDateFormat = tplFmtRFC3339Date;

    /* Property access may cache values before normal parsing runs. */
    CHKmalloc(snapshot = MsgDup((smsg_t *)pMsg));
    CHKmalloc(*json = json_object_new_object());
    CHKiRet(oversizeJsonAddMsg(*json, pMsg));
    getRawMsg(pMsg, &value, &valueLen);
    CHKiRet(oversizeJsonAddStringLen(*json, "rawmsg", value, valueLen));
    CHKiRet(oversizeJsonAddProp(*json, snapshot, "timereported", PROP_TIMESTAMP, &dateTpe));
    CHKiRet(oversizeJsonAddProp(*json, snapshot, "hostname", PROP_HOSTNAME, NULL));
    CHKiRet(oversizeJsonAddProp(*json, snapshot, "syslogtag", PROP_SYSLOGTAG, NULL));
    CHKiRet(oversizeJsonAddProp(*json, snapshot, "inputname", PROP_INPUTNAME, NULL));
    CHKiRet(oversizeJsonAddProp(*json, snapshot, "fromhost", PROP_FROMHOST, NULL));
    CHKiRet(oversizeJsonAddProp(*json, snapshot, "fromhost-ip", PROP_FROMHOST_IP, NULL));
    CHKiRet(oversizeJsonAddProp(*json, snapshot, "fromhost-port", PROP_FROMHOST_PORT, NULL));
    CHKiRet(oversizeJsonAddProp(*json, snapshot, "pri", PROP_PRI, NULL));
    CHKiRet(oversizeJsonAddProp(*json, snapshot, "syslogfacility", PROP_SYSLOGFACILITY, NULL));
    CHKiRet(oversizeJsonAddProp(*json, snapshot, "syslogseverity", PROP_SYSLOGSEVERITY, NULL));
    CHKiRet(oversizeJsonAddProp(*json, snapshot, "timegenerated", PROP_TIMEGENERATED, &dateTpe));
    CHKiRet(oversizeJsonAddProp(*json, snapshot, "programname", PROP_PROGRAMNAME, NULL));
    CHKiRet(oversizeJsonAddProp(*json, snapshot, "protocol-version", PROP_PROTOCOL_VERSION, NULL));
    CHKiRet(oversizeJsonAddProp(*json, snapshot, "structured-data", PROP_STRUCTURED_DATA, NULL));
    CHKiRet(oversizeJsonAddProp(*json, snapshot, "app-name", PROP_APP_NAME, NULL));
    CHKiRet(oversizeJsonAddProp(*json, snapshot, "procid", PROP_PROCID, NULL));
    CHKiRet(oversizeJsonAddProp(*json, snapshot, "msgid", PROP_MSGID, NULL));
#ifdef USE_LIBUUID
    if (pMsg->pszUUID == NULL) {
        json_object_object_add(*json, "uuid", NULL);
    } else {
        CHKiRet(oversizeJsonAddStringLen(*json, "uuid", pMsg->pszUUID, (rs_size_t)-1));
    }
#endif
    if (pMsg->json != NULL) {
        json_object_object_add(*json, "$!", json_object_get(pMsg->json));
    }

finalize_it:
    if (snapshot != NULL) msgDestruct(&snapshot);
    RETiRet;
}

/* Resets the error message flag. Must be done before processing config
 * files.
 */
void resetErrMsgsFlag(void) {
    ATOMIC_STORE_32BIT(&bHadErrMsgs, MUT_HAD_ERR_MSGS, 0);
}

int hadErrMsgs(void) {
    return ATOMIC_LOAD_32BIT(&bHadErrMsgs, MUT_HAD_ERR_MSGS);
}

/** @internal
 * Build and emit a single diagnostic line.
 *
 * - If iErrno != 0, append strerror(iErrno).
 * - If iErrCode is neither NO_ERRCODE nor RS_RET_ERR, append a help URL.
 * - Truncate to the configured max line length.
 * - Set the "had error" flag for LOG_ERR.
 */
/* Messages of this thread go to a callback instead of the log while set
 * (config reload report: the detached load must not repeat the config's
 * warnings in the running daemon's log). Only the main thread uses it.
 */
static __thread errmsgDivertFunc_t divertFunc = NULL;
static __thread void *divertCtx = NULL;

void errmsgSetDivert(errmsgDivertFunc_t func, void *ctx) {
    divertFunc = func;
    divertCtx = ctx;
}

static void doLogMsg(const int iErrno, const int iErrCode, const int severity, const char *msg) {
    char buf[2048];
    char errStr[1024];

    dbgprintf("Called LogMsg, msg: %s\n", msg);
    osf_write(OSF_TAG_MSG, msg);

    if (iErrno != 0) {
        rs_strerror_r(iErrno, errStr, sizeof(errStr));
        if (iErrCode == NO_ERRCODE || iErrCode == RS_RET_ERR) {
            snprintf(buf, sizeof(buf), "%s: %s [v%s]", msg, errStr, VERSION);
        } else {
            snprintf(buf, sizeof(buf), "%s: %s [v%s try https://www.rsyslog.com/e/%d ]", msg, errStr, VERSION,
                     iErrCode * -1);
        }
    } else {
        if (iErrCode == NO_ERRCODE || iErrCode == RS_RET_ERR) {
            snprintf(buf, sizeof(buf), "%s [v%s]", msg, VERSION);
        } else {
            snprintf(buf, sizeof(buf), "%s [v%s try https://www.rsyslog.com/e/%d ]", msg, VERSION, iErrCode * -1);
        }
    }
    buf[sizeof(buf) - 1] = '\0'; /* just to be on the safe side... */
    errno = 0;

    /* while a detached config is loaded on this thread, its own limit
     * applies, as it does for the config of the first load */
    /* threads that modules start while the config is loaded can log at any
     * time; pairs with the store in rsconf.c:load() */
    rsconf_t *const limitConf = rsconfLoadIsDetached() ? loadConf : PREFER_LOAD_PTR(&ourConf);
    const int msglen = (int)strlen(buf);
    if (msglen > glblGetMaxLine(limitConf)) {
        /* in extreme cases, our error messages may be longer than the configured
         * max message size. If so, we just truncate without further indication, as
         * anything else would probably lead to a death loop on error messages.
         * Note that we do not split, as we really do not anticipate there is
         * much value in supporting extremely short max message sizes - we assume
         * it's just a testbench thing. -- rgerhards, 2018-05-11
         */
        buf[glblGetMaxLine(limitConf)] = '\0'; /* space must be available! */
    }

    if (divertFunc != NULL) {
        divertFunc(divertCtx, severity, iErrCode, buf);
    } else {
        glblErrLogger(severity, iErrCode, (uchar *)buf);
    }

    if (severity == LOG_ERR) ATOMIC_STORE_32BIT(&bHadErrMsgs, MUT_HAD_ERR_MSGS, 1);
}

/* We now receive three parameters: one is the internal error code
 * which will also become the error message number, the second is
 * errno - if it is non-zero, the corresponding error message is included
 * in the text and finally the message text itself. Note that it is not
 * 100% clean to use the internal errcode, as it may be reached from
 * multiple actual error causes. However, it is much better than having
 * no error code at all (and in most cases, a single internal error code
 * maps to a specific error event).
 * rgerhards, 2008-06-27
 */
void __attribute__((format(printf, 3, 4))) LogError(const int iErrno, const int iErrCode, const char *fmt, ...) {
    va_list ap;
    char buf[2048];
    int lenBuf;

    va_start(ap, fmt);
    lenBuf = vsnprintf(buf, sizeof(buf), fmt, ap);
    if (lenBuf < 0) {
        memcpy(buf, "error message lost due to problem with vsnprintf",
               sizeof("error message lost due to problem with vsnprintf"));
    }
    va_end(ap);
    buf[sizeof(buf) - 1] = '\0'; /* just to be on the safe side... */

    doLogMsg(iErrno, iErrCode, LOG_ERR, buf);
}

/* We now receive three parameters: one is the internal error code
 * which will also become the error message number, the second is
 * errno - if it is non-zero, the corresponding error message is included
 * in the text and finally the message text itself. Note that it is not
 * 100% clean to use the internal errcode, as it may be reached from
 * multiple actual error causes. However, it is much better than having
 * no error code at all (and in most cases, a single internal error code
 * maps to a specific error event).
 * rgerhards, 2008-06-27
 */
void __attribute__((format(printf, 4, 5))) LogMsg(
    const int iErrno, const int iErrCode, const int severity, const char *fmt, ...) {
    va_list ap;
    char buf[2048];
    int lenBuf;

    va_start(ap, fmt);
    lenBuf = vsnprintf(buf, sizeof(buf), fmt, ap);
    if (lenBuf < 0) {
        memcpy(buf, "error message lost due to problem with vsnprintf",
               sizeof("error message lost due to problem with vsnprintf"));
    }
    va_end(ap);
    buf[sizeof(buf) - 1] = '\0'; /* just to be on the safe side... */

    doLogMsg(iErrno, iErrCode, severity, buf);
}


/* Write an oversize message to the oversize message error log.
 * We do NOT handle errors during writing that log other than emitting
 * yet another error message. The reason is that there really is nothing
 * else that we could do in that case.
 * rgerhards, 2018-05-03
 */
/* Oversize error files: one open descriptor per distinct path. The global
 * oversizemsg.errorfile and per-input overrides share this list, so an input
 * that names the global path writes through the same descriptor.
 */
struct oversizeFileEntry {
    char *path;
    int fd;
    int64 sizeLimit; /* effective limit: smallest non-zero limit seen for this path; 0 = none */
    sbool bLimitConflictWarned; /* warned already that writers use different limits */
    sbool bDiscardRefusedWarned; /* warned already that the file is not safe to discard */
    struct oversizeFileEntry *next;
};
static struct oversizeFileEntry *oversizeFileList = NULL;

/* Merge the size limit of the current writer into the file entry. If several
 * inputs share one file with different limits, the smallest non-zero limit is
 * enforced, so the file never grows beyond what any writer configured. This is
 * reported once, because it usually is a configuration oversight.
 */
static void ATTR_NONNULL() oversizeMergeSizeLimit(struct oversizeFileEntry *const e, const int64 sizeLimit) {
    if (sizeLimit == e->sizeLimit) return;
    if (!e->bLimitConflictWarned) {
        e->bLimitConflictWarned = 1;
        LogMsg(0, RS_RET_CONF_PARAM_INVLD, LOG_WARNING,
               "oversize message error file '%s' is used with different "
               "oversizemsg.errorfile.rotation.sizelimit values (%lld and %lld); "
               "the smallest non-zero limit is enforced",
               e->path, (long long)e->sizeLimit, (long long)sizeLimit);
    }
    if (sizeLimit > 0 && (e->sizeLimit == 0 || sizeLimit < e->sizeLimit)) {
        e->sizeLimit = sizeLimit;
    }
}

/* Check that the descriptor may be truncated: it must be a regular file, and
 * the configured path must name that very file directly, not through a
 * symbolic link. Truncation destroys data, so we only do it on the file the
 * operator configured. lstat() on the path plus the dev/inode comparison with
 * the open descriptor also catches a path that was replaced after opening.
 */
static int ATTR_NONNULL() oversizeMayDiscard(const struct oversizeFileEntry *const e, const struct stat *const fdSt) {
    struct stat pathSt;

    if (!S_ISREG(fdSt->st_mode)) return 0;
    if (lstat(e->path, &pathSt) != 0) return 0;
    if (!S_ISREG(pathSt.st_mode)) return 0;
    return pathSt.st_dev == fdSt->st_dev && pathSt.st_ino == fdSt->st_ino;
}

/* If appending toWrite bytes would push the file beyond its size limit,
 * discard the current content and start anew. The file size is taken from
 * fstat() on every check: oversize records are rare, and this way external
 * truncation or removal of the file (e.g. by logrotate) is honoured.
 * A single record larger than the limit is still written (to the then empty
 * file), so the file exceeds the limit by at most that one record.
 * If the file is not safe to discard (see oversizeMayDiscard()), it is left
 * untouched and appended to as without a limit; this is reported once.
 */
static void ATTR_NONNULL() oversizeEnforceSizeLimit(struct oversizeFileEntry *const e, const size_t toWrite) {
    struct stat st;

    if (e->sizeLimit <= 0) return;
    if (fstat(e->fd, &st) != 0) {
        LogError(errno, RS_RET_IO_ERROR, "error checking size of oversize message log file %s", e->path);
        return;
    }
    if (st.st_size == 0 || (int64)st.st_size + (int64)toWrite <= e->sizeLimit) return;
    if (!oversizeMayDiscard(e, &st)) {
        if (!e->bDiscardRefusedWarned) {
            e->bDiscardRefusedWarned = 1;
            LogError(0, RS_RET_IO_ERROR,
                     "oversize message log file '%s' reached its size limit, but is not discarded "
                     "because the path is not a regular file or is a symbolic link; "
                     "oversizemsg.errorfile.rotation.sizelimit is not enforced for it",
                     e->path);
        }
        return;
    }
    if (ftruncate(e->fd, 0) != 0) {
        LogError(errno, RS_RET_IO_ERROR, "error discarding oversize message log file %s at size limit", e->path);
        return;
    }
    LogMsg(0, RS_RET_OK, LOG_INFO,
           "oversize message log file '%s' reached its size limit of %lld bytes "
           "(oversizemsg.errorfile.rotation.sizelimit); previous content discarded, starting anew",
           e->path, (long long)e->sizeLimit);
}

/* Append one JSON line describing pMsg to the file of entry e. */
static rsRetVal ATTR_NONNULL() writeOversizeRecord(struct oversizeFileEntry *const e, const smsg_t *const pMsg) {
    struct json_object *json = NULL;
    char *rendered = NULL;
    struct json_object *jval;
    uchar *buf;
    size_t toWrite;
    ssize_t wrRet;
    int dummy;
    DEFiRet;

    if (e->fd == -1) {
        e->fd = open(e->path, O_WRONLY | O_CREAT | O_APPEND | O_LARGEFILE | O_CLOEXEC,
                     S_IRUSR | S_IWUSR | S_IRGRP | S_IWGRP);
        if (e->fd == -1) {
            LogError(errno, RS_RET_ERR, "error opening oversize message log file %s", e->path);
            FINALIZE;
        }
    }

    CHKiRet(oversizeJsonFromMsg(&json, pMsg));

    /* Preserve the historical oversize errorfile field name while also
     * emitting the regular full-message JSON field "inputname".
     */
    getInputName(pMsg, &buf, &dummy);
    CHKmalloc(jval = json_object_new_string((char *)buf));
    json_object_object_add(json, "input", jval);

    CHKmalloc(rendered = strdup((char *)fjson_object_to_json_string(json)));

    toWrite = strlen(rendered) + 1;
    /* Note: we overwrite the '\0' terminator with '\n' -- so we avoid
     * calling malloc() -- write() does NOT need '\0'!
     */
    rendered[toWrite - 1] = '\n'; /* NO LONGER A STRING! */
    oversizeEnforceSizeLimit(e, toWrite);
    wrRet = write(e->fd, rendered, toWrite);
    if (wrRet != (ssize_t)toWrite) {
        LogError(errno, RS_RET_IO_ERROR, "error writing oversize message log file %s, write returned %lld", e->path,
                 (long long)wrRet);
    }

finalize_it:
    free(rendered);
    if (json != NULL) {
        fjson_object_put(json);
    }
    RETiRet;
}

/* Write pMsg to file, enforcing sizeLimit. Must be called with oversizeMsgLogMut held. */
static rsRetVal ATTR_NONNULL()
    writeOversizeToFile(const uchar *const file, const int64 sizeLimit, const smsg_t *const pMsg) {
    struct oversizeFileEntry *e;
    DEFiRet;

    for (e = oversizeFileList; e != NULL; e = e->next) {
        if (!strcmp(e->path, (const char *)file)) break;
    }
    if (e == NULL) {
        CHKmalloc(e = calloc(1, sizeof(*e)));
        if ((e->path = strdup((const char *)file)) == NULL) {
            free(e);
            ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
        }
        e->fd = -1;
        e->sizeLimit = sizeLimit;
        e->next = oversizeFileList;
        oversizeFileList = e;
    } else {
        oversizeMergeSizeLimit(e, sizeLimit);
    }
    iRet = writeOversizeRecord(e, pMsg);

finalize_it:
    RETiRet;
}

rsRetVal ATTR_NONNULL() writeOversizeMessageLog(const smsg_t *const pMsg) {
    return writeOversizeMessageLogOpts(NULL, pMsg);
}

rsRetVal ATTR_NONNULL(2) writeOversizeMessageLogOpts(const oversize_opts_t *const opts, const smsg_t *const pMsg) {
    const uchar *file;
    int64 sizeLimit;
    DEFiRet;
    ISOBJ_TYPE_assert(pMsg, msg);

    file = (opts != NULL && opts->error_file != NULL) ? opts->error_file : glblGetOversizeMsgErrorFile(runConf);
    if (file == NULL) {
        FINALIZE;
    }
    sizeLimit = oversizeOptsSizeLimit(opts, glblGetOversizeMsgErrorFileSizeLimit(runConf));

    pthread_mutex_lock(&oversizeMsgLogMut);
    iRet = writeOversizeToFile(file, sizeLimit, pMsg);
    pthread_mutex_unlock(&oversizeMsgLogMut);

finalize_it:
    RETiRet;
}

static void closeOversizeFileList(void) {
    struct oversizeFileEntry *e;
    for (e = oversizeFileList; e != NULL; e = e->next) {
        if (e->fd != -1) {
            close(e->fd);
            e->fd = -1;
        }
    }
}


void errmsgDoHUP(void) {
    pthread_mutex_lock(&oversizeMsgLogMut);
    closeOversizeFileList();
    pthread_mutex_unlock(&oversizeMsgLogMut);
}


void errmsgExit(void) {
    struct oversizeFileEntry *e;
    closeOversizeFileList();
    while (oversizeFileList != NULL) {
        e = oversizeFileList;
        oversizeFileList = e->next;
        free(e->path);
        free(e);
    }
}
