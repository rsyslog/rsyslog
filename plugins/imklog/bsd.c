/* SPDX-License-Identifier: Apache-2.0 */

/* combined imklog driver for BSD and Linux
 *
 * This contains OS-specific functionality to read the BSD
 * or Linux kernel log. For a general overview, see head comment in
 * imklog.c. This started out as the BSD-specific drivers, but it
 * turned out that on modern Linux the implementation details
 * are very small, and so we use a single driver for both OS's with
 * a little help of conditional compilation.
 *
 * Copyright 2008-2023 Adiscon GmbH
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
#ifdef HAVE_CONFIG_H
    #include "config.h"
#endif
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <string.h>
#include <ctype.h>
#ifdef OS_LINUX
    #include <sys/klog.h>
#endif

#include "rsyslog.h"
#include "srUtils.h"
#include "debug.h"
#include "imklog.h"

/* globals */
static int fklog = -1; /* kernel log fd */
/* nonzero if the next data read continues a line whose first part was
 * already submitted (split at maxMessageSize or flushed when the read
 * loop ended). Such a fragment has no kernel prefix: it must not be
 * parsed for a PRI or a timestamp.
 */
static int bNextIsContinuation = 0;

#ifndef _PATH_KLOG
    #ifdef OS_LINUX
        #define _PATH_KLOG "/proc/kmsg"
    #else
        #define _PATH_KLOG "/dev/klog"
    #endif
#endif


#ifdef OS_LINUX
    /* Limits for a kernel timestamp "[secs.usecs]" that we accept as message
     * time. Nine seconds digits (about 31 years of uptime) keep the value below
     * LONG_MAX also where long has 32 bits. The slack covers the drift between
     * the kernel log clock and CLOCK_MONOTONIC.
     */
    #define KERN_TS_MAX_SEC_DIGITS 9
    #define KERN_TS_SLACK_SECS 60L

/* submit a message to imklog Syslog() API. In this function, we check if
 * a kernel timestamp is present and, if so, extract and strip it.
 * Note that this is heavily Linux specific and thus is not compiled or
 * used for BSD.
 * Special thanks to Lennart Poettering for suggesting on how to convert
 * the kernel timestamp to a realtime timestamp. This method depends on
 * the fact the the kernel timestamp is written using the monotonic clock.
 * Shall that change (very unlikely), this code must be changed as well. Note
 * that due to the way we generate the delta, we are unable to write the
 * absolutely correct timestamp (system call overhead of the clock calls
 * prevents us from doing so). However, the difference is very minor.
 * rgerhards, 2011-06-24
 */
static void submitSyslog(modConfData_t *pModConf, syslog_pri_t pri, uchar *buf, const int bContinuation) {
    long secs;
    long usecs;
    long secOffs;
    long usecOffs;
    unsigned i;
    int endpri;
    unsigned nDigits;
    int bPlausible = 1; /* kernel timestamp value can be used as message time */
    struct timespec monotonic, realtime;
    struct timeval tv;
    struct timeval *tp = NULL;

    if (bContinuation) goto done;

    /* find end of pri. All scans below stop at the string terminator:
     * buf may be empty or shorter than a kernel prefix, and the bytes
     * behind its terminator are stale data or outside the buffer.
     */
    if (buf[0] != '<') goto done;
    endpri = 1;
    while (endpri < 5 && buf[endpri] != '\0' && buf[endpri] != '>') ++endpri;
    if (endpri > 4 || buf[endpri] != '>' || buf[endpri + 1] != '[') goto done;
    DBGPRINTF("imklog: kernel timestamp detected, extracting it\n");

    /* we now try to parse the timestamp. iff it parses, we assume
     * it is a timestamp. Otherwise we know for sure it is no ts ;)
     */
    i = endpri + 2; /* space or first digit after '[' */
    while (buf[i] && isspace(buf[i])) ++i; /* skip space */
    /* The kernel prints "%5lu.%06lu". The text between the brackets can
     * also come from a user process name when the kernel prints no
     * timestamp, so the digit runs are not trusted: we stop accumulating
     * once a value exceeds what a real timestamp can hold (no signed
     * overflow) and only remember that the value is implausible. The
     * syntax check below is unchanged, so stripping works as before.
     */
    secs = 0;
    nDigits = 0;
    while (buf[i] && isdigit(buf[i])) {
        if (nDigits < KERN_TS_MAX_SEC_DIGITS) secs = secs * 10 + buf[i] - '0';
        ++nDigits;
        ++i;
    }
    if (nDigits > KERN_TS_MAX_SEC_DIGITS) bPlausible = 0;
    if (buf[i] != '.') {
        DBGPRINTF("no dot --> no kernel timestamp\n");
        goto done; /* no TS! */
    }

    ++i; /* skip dot */
    usecs = 0;
    nDigits = 0;
    while (buf[i] && isdigit(buf[i])) {
        if (nDigits < 6) usecs = usecs * 10 + buf[i] - '0';
        ++nDigits;
        ++i;
    }
    if (nDigits > 6) bPlausible = 0; /* kernel prints exactly 6 digits */
    if (buf[i] != ']') {
        DBGPRINTF("no trailing ']' --> no kernel timestamp\n");
        goto done; /* no TS! */
    }
    ++i; /* skip ']' */

    /* we have a timestamp */
    DBGPRINTF("kernel timestamp is %ld %ld\n", secs, usecs);
    if (!pModConf->bKeepKernelStamp) {
        memmove(buf + endpri + 1, buf + i, strlen((char *)buf + i) + 1);
    }

    if (!pModConf->bParseKernelStamp) {
        DBGPRINTF("imklog/bsd: parseKernelStamp not set, ignoring kernel timestamp\n");
        goto done;
    }

    if (!bPlausible) {
        DBGPRINTF("imklog/bsd: kernel timestamp out of range, using reception time\n");
        goto done;
    }

    clock_gettime(CLOCK_MONOTONIC, &monotonic);
    clock_gettime(CLOCK_REALTIME, &realtime);
    /* The kernel timestamp is the time since boot, so it cannot be later
     * than the current monotonic clock (plus slack). Anything beyond
     * that is not a timestamp of this boot (e.g. a user process name on a
     * kernel without printk timestamps, or a LogPath replay from another
     * system) and would produce a bogus message time.
     */
    if (secs > monotonic.tv_sec + KERN_TS_SLACK_SECS) {
        DBGPRINTF("imklog/bsd: kernel timestamp %ld is later than uptime %ld, using reception time\n", secs,
                  (long)monotonic.tv_sec);
        goto done;
    }
    secOffs = realtime.tv_sec - monotonic.tv_sec;
    usecOffs = (realtime.tv_nsec - monotonic.tv_nsec) / 1000;
    if (usecOffs < 0) {
        secOffs--;
        usecOffs += 1000000l;
    }

    usecs += usecOffs;
    if (usecs > 999999l) {
        secs++;
        usecs -= 1000000l;
    }
    secs += secOffs;
    tv.tv_sec = secs;
    tv.tv_usec = usecs;
    tp = &tv;

done:
    Syslog(pModConf, pri, buf, tp, !bContinuation);
}
#else /* now comes the BSD "code" (just a shim) */
static void submitSyslog(modConfData_t *pModConf, syslog_pri_t pri, uchar *buf, const int bContinuation) {
    Syslog(pModConf, pri, buf, NULL, !bContinuation);
}
#endif /* #ifdef LINUX */


static uchar *GetPath(modConfData_t *pModConf) {
    return pModConf->pszPath ? pModConf->pszPath : (uchar *)_PATH_KLOG;
}

#ifdef OS_LINUX
static int origConsoleLogLevel = -1; /* console log level before we changed it, -1 if unknown */

/* obtain the current console log level, which is the first field of
 * /proc/sys/kernel/printk (there is no klogctl() action to query it).
 * Returns -1 if it cannot be determined.
 */
static int getConsoleLogLevel(void) {
    FILE *fp;
    int level = -1;

    if ((fp = fopen("/proc/sys/kernel/printk", "r")) != NULL) {
        if (fscanf(fp, "%d", &level) != 1) level = -1;
        fclose(fp);
    }
    return level;
}
#endif /* #ifdef OS_LINUX */

/* open the kernel log - will be called inside the willRun() imklog
 * entry point. -- rgerhards, 2008-04-09
 */
rsRetVal klogWillRunPrePrivDrop(modConfData_t *pModConf) {
    char errmsg[2048];
    DEFiRet;

    bNextIsContinuation = 0;
    fklog = open((char *)GetPath(pModConf), O_RDONLY, 0);
    if (fklog < 0) {
        imklogLogIntMsg(LOG_ERR, "imklog: cannot open kernel log (%s): %s.", GetPath(pModConf),
                        rs_strerror_r(errno, errmsg, sizeof(errmsg)));
        ABORT_FINALIZE(RS_RET_ERR_OPEN_KLOG);
    }

#ifdef OS_LINUX
    /* Set level of kernel console messaging.. */
    if (pModConf->console_log_level != -1) {
        int r;
        /* remember the current level so that klogAfterRun() can restore it */
        origConsoleLogLevel = getConsoleLogLevel();
        r = klogctl(8, NULL, pModConf->console_log_level);
        if (r != 0) {
            imklogLogIntMsg(LOG_WARNING, "imklog: cannot set console log level: %s",
                            rs_strerror_r(errno, errmsg, sizeof(errmsg)));
            /* make sure we do not try to re-set! */
            pModConf->console_log_level = -1;
        } else if (origConsoleLogLevel == -1) {
            imklogLogIntMsg(LOG_WARNING,
                            "imklog: cannot determine previous console log level, "
                            "it will not be restored on shutdown");
        } else if (origConsoleLogLevel < 1 || origConsoleLogLevel > 8) {
            /* klogctl() only accepts levels 1..8 */
            imklogLogIntMsg(LOG_WARNING,
                            "imklog: previous console log level %d is outside the settable "
                            "range 1..8, it will not be restored on shutdown",
                            origConsoleLogLevel);
            origConsoleLogLevel = -1;
        }
    }
#endif /* #ifdef OS_LINUX */

finalize_it:
    RETiRet;
}

/* make sure the kernel log is readable after dropping privileges
 */
rsRetVal klogWillRunPostPrivDrop(modConfData_t *pModConf) {
    char errmsg[2048];
    int r;
    DEFiRet;

    /* this normally returns EINVAL */
    /* on an OpenVZ VM, we get EPERM */
    r = read(fklog, NULL, 0);
    if (r < 0 && errno != EINVAL) {
        imklogLogIntMsg(LOG_ERR, "imklog: cannot open kernel log (%s): %s.", GetPath(pModConf),
                        rs_strerror_r(errno, errmsg, sizeof(errmsg)));
        close(fklog);
        fklog = -1;
        ABORT_FINALIZE(RS_RET_ERR_OPEN_KLOG);
    }

finalize_it:
    RETiRet;
}


/* receive buffer for maxMessageSize values above the stack buffer size;
 * allocated on first use and kept until klogAfterRun()
 */
static uchar *rcv_heap = NULL;

/* Read kernel log while data are available, split into lines.
 * Returns RS_RET_EOF if read() reported end of file and RS_RET_READ_ERR
 * if a read error occurred. In the latter case, the kernel log is closed.
 */
static rsRetVal readklog(modConfData_t *pModConf) {
    char *p, *q;
    int len, i;
    int iMaxLine;
    uchar bufRcv[128 * 1024 + 1];
    char errmsg[2048];
    uchar *pRcv = NULL; /* receive buffer */
    DEFiRet;

    iMaxLine = klog_getMaxLine();

    /* we optimize performance: if iMaxLine is below our fixed size buffer (which
     * usually is sufficiently large), we use this buffer. if it is higher, heap memory
     * is used. We could use alloca() to achive a similar aspect, but there are so
     * many issues with alloca() that I do not want to take that route.
     * rgerhards, 2008-09-02
     */
    if ((size_t)iMaxLine < sizeof(bufRcv) - 1) {
        pRcv = bufRcv;
    } else {
        /* compute in size_t: iMaxLine + 1 overflows int for INT_MAX */
        if (rcv_heap == NULL) rcv_heap = (uchar *)malloc((size_t)iMaxLine + 1);
        if ((pRcv = rcv_heap) == NULL) {
            iMaxLine = sizeof(bufRcv) - 1; /* better this than noting */
            pRcv = bufRcv;
        }
    }

    len = 0;
    for (;;) {
        dbgprintf("imklog(BSD/Linux) waiting for kernel log line\n");
        i = read(fklog, pRcv + len, iMaxLine - len);
        if (i > 0) {
            pRcv[i + len] = '\0';
        } else {
            if (i == 0) {
                iRet = RS_RET_EOF;
            } else if (errno != EINTR && errno != EAGAIN) {
                imklogLogIntMsg(LOG_ERR, "imklog: error reading kernel log - shutting down: %s",
                                rs_strerror_r(errno, errmsg, sizeof(errmsg)));
                close(fklog);
                fklog = -1;
                iRet = RS_RET_READ_ERR;
            }
            break;
        }

        for (p = (char *)pRcv; (q = strchr(p, '\n')) != NULL; p = q + 1) {
            *q = '\0';
            submitSyslog(pModConf, LOG_INFO, (uchar *)p, bNextIsContinuation);
            bNextIsContinuation = 0;
        }
        len = strlen(p);
        if (len >= iMaxLine - 1) {
            submitSyslog(pModConf, LOG_INFO, (uchar *)p, bNextIsContinuation);
            bNextIsContinuation = 1;
            len = 0;
        }
        if (len > 0) memmove(pRcv, p, len + 1);
    }
    if (len > 0) {
        submitSyslog(pModConf, LOG_INFO, pRcv, bNextIsContinuation);
        bNextIsContinuation = 1;
    }
    RETiRet;
}


/* to be called in the module's AfterRun entry point
 * rgerhards, 2008-04-09
 */
rsRetVal ATTR_NONNULL() klogAfterRun(modConfData_t *const pModConf __attribute__((unused))) {
    DEFiRet;
    free(rcv_heap);
    rcv_heap = NULL;
    if (fklog != -1) close(fklog);
#ifdef OS_LINUX
    /* Restore the console log level we changed at startup. This needs the
     * privilege to change it (CAP_SYSLOG), which may have been dropped.
     */
    if (pModConf->console_log_level != -1 && origConsoleLogLevel != -1) {
        if (klogctl(8, NULL, origConsoleLogLevel) != 0) {
            char errmsg[2048];
            imklogLogIntMsg(LOG_WARNING, "imklog: cannot restore console log level to %d: %s", origConsoleLogLevel,
                            rs_strerror_r(errno, errmsg, sizeof(errmsg)));
        }
    }
#endif
    RETiRet;
}


/* to be called in the module's WillRun entry point, this is the main
 * "message pull" mechanism.
 * rgerhards, 2008-04-09
 */
rsRetVal klogLogKMsg(modConfData_t *pModConf) {
    static int bEOFReported = 0; /* EOF on the kernel log was already reported */
    DEFiRet;
    iRet = readklog(pModConf);
    if (iRet == RS_RET_EOF) {
        /* The kernel log devices block instead of returning EOF. EOF only
         * happens if LogPath is e.g. a regular file or a FIFO without a
         * writer. Retrying immediately would spin, so wait a bit before
         * checking for new data.
         */
        if (!bEOFReported) {
            imklogLogIntMsg(LOG_WARNING,
                            "imklog: end of file reached on kernel log (%s), "
                            "checking for new data once per second",
                            GetPath(pModConf));
            bEOFReported = 1;
        }
        srSleep(1, 0);
        iRet = RS_RET_OK;
    }
    RETiRet;
}


/* provide the (system-specific) default facility for internal messages.
 * Linux has historically used "kern", other platforms use "syslog".
 * rgerhards, 2008-04-14
 */
int klogFacilIntMsg(void) {
#ifdef OS_LINUX
    return LOG_KERN;
#else
    return LOG_SYSLOG;
#endif
}
