/* SPDX-License-Identifier: Apache-2.0 */

/*! \file srUtils.h
 *  \brief General, small utilities that fit nowhere else.
 *
 * \author  Rainer Gerhards <rgerhards@adiscon.com>
 * \date    2003-09-09
 *          Coding begun.
 *
 * Copyright 2003-2018 Rainer Gerhards and Adiscon GmbH.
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
#ifndef __SRUTILS_H_INCLUDED__
#define __SRUTILS_H_INCLUDED__ 1

#include <stdlib.h>
#include <stdint.h>
#include <limits.h>
#include <sys/types.h>
#include <sys/stat.h>

/* syslog names */
#ifndef LOG_MAKEPRI
    #define LOG_MAKEPRI(fac, pri) (((fac) << 3) | (pri))
#endif
#define INTERNAL_NOPRI 0x10 /* the "no priority" priority */
#define TABLE_NOPRI 0 /* Value to indicate no priority in f_pmask */
#define TABLE_ALLPRI 0xFF /* Value to indicate all priorities in f_pmask */
#define LOG_MARK LOG_MAKEPRI(LOG_NFACILITIES, 0) /* mark "facility" */

typedef struct syslogName_s {
    const char *c_name;
    int c_val;
} syslogName_t;

extern syslogName_t syslogPriNames[];
extern syslogName_t syslogFacNames[];

/**
 * A reimplementation of itoa(), as this is not available
 * on all platforms. We used the chance to make an interface
 * that fits us well, so it is no longer plain itoa().
 *
 * This method works with the US-ASCII alphabet. If you port this
 * to e.g. EBCDIC, you need to make a small adjustment. Keep in mind,
 * that on the wire it MUST be US-ASCII, so basically all you need
 * to do is replace the constant '0' with 0x30 ;).
 *
 * \param pBuf Caller-provided buffer that will receive the
 *              generated ASCII string.
 *
 * \param iLenBuf Length of the caller-provided buffer.
 *
 * \param iToConv The integer to be converted.
 */
rsRetVal srUtilItoA(char *pBuf, int iLenBuf, number_t iToConv);

/**
 * A method to duplicate a string for which the length is known.
 * Len must be the length in characters WITHOUT the trailing
 * '\0' byte.
 * rgerhards, 2007-07-10
 */
unsigned char *srUtilStrDup(unsigned char *pOld, size_t len);
/**
 * A method to create a directory and all its missing parents for
 * a given file name. Please not that the rightmost element is
 * considered to be a file name and thus NO directory is being created
 * for it.
 * added 2007-07-17 by rgerhards
 */
int makeFileParentDirs(const uchar *const szFile,
                       const size_t lenFile,
                       const mode_t mode,
                       const uid_t uid,
                       const gid_t gid,
                       const int bFailOnChown,
                       const int bTrustedLinks);
int openTrustedLinks(const char *path, int flags, mode_t mode);
/* result of openLinksByOwner() and of findForeignLink() */
typedef struct linkInfo_s {
    int bRefused; /* the path was refused because of a link; the fields below describe that link */
    char name[1024]; /* path of the link; only its name inside its directory where the path is not available */
    struct stat sbLink; /* its status */
    int bTargetOwner; /* targetOwner is set; if not, the owner of the target does not matter */
    uid_t targetOwner; /* owner of the target (or of the next link) */
    int bParentDir; /* the link itself is fine, but ".." follows it in the path */
    int bOwnerRequired; /* the path was opened, but only because the file belongs to ownerRequired */
    uid_t ownerRequired;
} linkInfo_t;
int openLinksByOwner(const char *path, int flags, linkInfo_t *info);
int findForeignLink(const char *path, int bOwnerRule, int bUseOpenat2, linkInfo_t *info);
/* Limits the number of messages about links, see linkReportCheck(). Must be
 * zero-initialized. The caller must serialize access. */
#define LINK_REPORTS_MAX 256
#define LINK_REPORTS_PERIOD 600 /* seconds */
#define LINK_REPORTS_MSGS 10 /* max messages per period */
typedef struct linkReports_s {
    struct {
        dev_t dev;
        ino_t ino;
        time_t ctime;
        uid_t targetOwner;
        const void *user;
        time_t firstSeen;
        time_t lastSeen; /* 0: entry not used */
        sbool bReported;
    } tab[LINK_REPORTS_MAX];
    time_t periodStart;
    int nMsgs;
} linkReports_t;
typedef enum { LINK_REPORT_NO, LINK_REPORT_LATER, LINK_REPORT_YES, LINK_REPORT_LAST } linkReportResult_t;
linkReportResult_t linkReportCheck(linkReports_t *reports, const linkInfo_t *info, const void *user, int delay);
int execProg(uchar *program, int bWait, uchar *arg1, uchar *arg2);
void skipWhiteSpace(uchar **pp);
rsRetVal genFileName(
    uchar **ppName, uchar *pDirName, size_t lenDirName, uchar *pFName, size_t lenFName, int64_t lNum, int lNumDigits);
int getNumberDigits(long lNum);
rsRetVal timeoutComp(struct timespec *pt, long iTimeout);
long timeoutVal(struct timespec *pt);
void mutexCancelCleanup(void *arg);
void srSleep(int iSeconds, int iuSeconds);
char *rs_strerror_r(int errnum, char *buf, size_t buflen);
int decodeSyslogName(uchar *name, syslogName_t *codetab);
int getSubString(uchar **ppSrc, char *pDst, size_t DstSize, char cSep);
rsRetVal getFileSize(uchar *pszName, off_t *pSize);
int containsGlobWildcard(char *str);
void seedRandomNumber(void);
void seedRandomNumberForChild(void);
#define MAX_RANDOM_NUMBER RAND_MAX
long int randomNumber(void);
long long currentTimeMills(void);
rsRetVal ATTR_NONNULL() split_binary_parameters(uchar **const szBinary,
                                                char ***const aParams,
                                                int *const iParams,
                                                es_str_t *const param_binary);

#endif /* #ifndef __SRUTILS_H_INCLUDED__ */
