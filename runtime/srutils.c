/* SPDX-License-Identifier: LGPL-3.0-or-later */
/**\file srUtils.c
 * \brief General utilties that fit nowhere else.
 *
 * The namespace for this file is "srUtil".
 *
 * \author  Rainer Gerhards <rgerhards@adiscon.com>
 * \date    2003-09-09
 *          Coding begun.
 *
 * Copyright 2003-2026 Rainer Gerhards and Adiscon GmbH.
 *
 * This file is part of the rsyslog runtime library.
 *
 * The rsyslog runtime library is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * The rsyslog runtime library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public License
 * along with the rsyslog runtime library.  If not, see <http://www.gnu.org/licenses/>.
 *
 * A copy of the GPL can be found in the file "COPYING" in this distribution.
 * A copy of the LGPL can be found in the file "COPYING.LESSER" in this distribution.
 */
#include "config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <signal.h>
#include <assert.h>
#include <limits.h>
#include <sys/wait.h>
#include <ctype.h>
#include <inttypes.h>
#include <fcntl.h>
#include <dirent.h>
#ifdef __linux__
    #include <sys/vfs.h>
    #include <linux/magic.h>
    #include <sys/syscall.h>
    #ifdef SYS_openat2
        #include <linux/openat2.h>
    #endif
#endif

#include "rsyslog.h"
#include "srUtils.h"
#include "obj.h"
#include "errmsg.h"
#include "glbl.h"
#include "rsconf.h"
#include "unicode-helper.h"

#if _POSIX_TIMERS <= 0
    #include <sys/time.h>
#endif

/* here we host some syslog specific names. There currently is no better place
 * to do it, but over here is also not ideal... -- rgerhards, 2008-02-14
 * rgerhards, 2008-04-16: note in LGPL move: the code tables below exist in
 * the same way in BSD, so it is not a problem to move them from GPLv3 to LGPL.
 * And nobody modified them since it was under LGPL, so we can also move it
 * to ASL 2.0.
 */
syslogName_t syslogPriNames[] = {
    {"alert", LOG_ALERT},     {"crit", LOG_CRIT},       {"debug", LOG_DEBUG},
    {"emerg", LOG_EMERG},     {"err", LOG_ERR},         {"error", LOG_ERR}, /* DEPRECATED */
    {"info", LOG_INFO},       {"none", INTERNAL_NOPRI}, /* INTERNAL */
    {"notice", LOG_NOTICE},   {"panic", LOG_EMERG}, /* DEPRECATED */
    {"warn", LOG_WARNING}, /* DEPRECATED */
    {"warning", LOG_WARNING}, {"*", TABLE_ALLPRI},      {NULL, -1}};

#ifndef LOG_AUTHPRIV
    #define LOG_AUTHPRIV LOG_AUTH
#endif
syslogName_t syslogFacNames[] = {
    {"auth", LOG_AUTH},
    {"authpriv", LOG_AUTHPRIV},
    {"cron", LOG_CRON},
    {"daemon", LOG_DAEMON},
    {"kern", LOG_KERN},
    {"lpr", LOG_LPR},
    {"mail", LOG_MAIL},
    {"mark", LOG_MARK}, /* INTERNAL */
    {"news", LOG_NEWS},
    {"ntp", (12 << 3)}, /* NTP, perhaps BSD-specific? */
    {"security", LOG_AUTH}, /* DEPRECATED */
    {"bsd_security", (13 << 3)}, /* BSD-specific, unfortunatly with duplicate name... */
    {"syslog", LOG_SYSLOG},
    {"user", LOG_USER},
    {"uucp", LOG_UUCP},
#if defined(_AIX) /* AIXPORT : These are necessary for AIX */
    {"caa", LOG_CAA},
    {"aso", LOG_ASO},
#endif
#if defined(LOG_FTP)
    {"ftp", LOG_FTP},
#endif
#if defined(LOG_AUDIT)
    {"audit", LOG_AUDIT},
#endif
    {"console", (14 << 3)}, /* BSD-specific priority */
    {"local0", LOG_LOCAL0},
    {"local1", LOG_LOCAL1},
    {"local2", LOG_LOCAL2},
    {"local3", LOG_LOCAL3},
    {"local4", LOG_LOCAL4},
    {"local5", LOG_LOCAL5},
    {"local6", LOG_LOCAL6},
    {"local7", LOG_LOCAL7},
    {"invld", LOG_INVLD},
    {NULL, -1},
};

/* ################################################################# *
 * private members                                                   *
 * ################################################################# */

/* As this is not a "real" object, there won't be any private
 * members in this file.
 */

/* ################################################################# *
 * public members                                                    *
 * ################################################################# */

rsRetVal srUtilItoA(char *pBuf, int iLenBuf, number_t iToConv) {
    int i;
    int bIsNegative;
    char szBuf[64]; /* sufficiently large for my lifespan and those of my children... ;) */

    assert(pBuf != NULL);
    assert(iLenBuf > 1); /* This is actually an app error and as thus checked for... */

    if (iToConv < 0) {
        bIsNegative = RSTRUE;
        iToConv *= -1;
    } else
        bIsNegative = RSFALSE;

    /* first generate a string with the digits in the reverse direction */
    i = 0;
    do {
        szBuf[i++] = iToConv % 10 + '0';
        iToConv /= 10;
    } while (iToConv > 0); /* warning: do...while()! */
    --i; /* undo last increment - we were pointing at NEXT location */

    /* make sure we are within bounds... */
    if (i + 2 > iLenBuf) /* +2 because: a) i starts at zero! b) the \0 byte */
        return RS_RET_PROVIDED_BUFFER_TOO_SMALL;

    /* then move it to the right direction... */
    if (bIsNegative == RSTRUE) *pBuf++ = '-';
    while (i >= 0) *pBuf++ = szBuf[i--];
    *pBuf = '\0'; /* terminate it!!! */

    return RS_RET_OK;
}

uchar *srUtilStrDup(uchar *pOld, size_t len) {
    uchar *pNew;

    assert(pOld != NULL);

    if ((pNew = malloc(len + 1)) != NULL) memcpy(pNew, pOld, len + 1);

    return pNew;
}


/* creates a path recursively
 * Return 0 on success, -1 otherwise. On failure, errno * hold the last OS error.
 * Param "mode" holds the mode that all non-existing directories are to be
 * created with.
 * Note that we have a potential race inside that code, a race that even exists
 * outside of the rsyslog process (if multiple instances run, or other programs
 * generate directories): If the directory does not exist, a context switch happens,
 * at that moment another process creates it, then our creation on the context
 * switch back fails. This actually happened in practice, and depending on the
 * configuration it is even likely to happen. We can not solve this situation
 * with a mutex, as that works only within out process space. So the solution
 * is that we take the optimistic approach, try the creation, and if it fails
 * with "already exists" we go back and do one retry of the check/create
 * sequence. That should then succeed. If the directory is still not found but
 * the creation fails in the similar way, we return an error on that second
 * try because otherwise we would potentially run into an endless loop.
 * loop. -- rgerhards, 2010-03-25
 * The likeliest scenario for a prolonged contest of creating the parent directiories
 * is within our process space. This can happen with a high probability when two
 * threads, that want to start logging to files within same directory tree, are
 * started close to each other. We should fix what we can. -- nipakoo, 2017-11-25
 * The path is walked via directory descriptors (mkdirat()/openat()) instead of
 * looking up the full name again for each system call. This matters when we
 * set the owner: the parent of a new directory often belongs to an account
 * other than the one we run under (usually the one we hand directories to),
 * and that account can rename entries inside it at any time. So the owner must
 * be set on the very object we created, not on whatever a second lookup of its
 * name finds (see chownNewDir()).
 */

/* flags to open a directory merely as the anchor for the next path component;
 * like the path lookup this replaces, that must need no more than search
 * permission.
 */
#if defined(O_PATH)
    #define DIR_ANCHOR_FLAGS (O_PATH | O_DIRECTORY | O_CLOEXEC)
#elif defined(O_SEARCH)
    #define DIR_ANCHOR_FLAGS (O_SEARCH | O_DIRECTORY | O_CLOEXEC)
#else
    #define DIR_ANCHOR_FLAGS (O_RDONLY | O_DIRECTORY | O_CLOEXEC)
#endif

/* Check that the directory fd refers to has no entries.
 * Returns 0 if so, -1 otherwise (errno is set).
 */
static int chkDirEmpty(const int fd) {
    struct dirent *de;
    DIR *dir;
    int eSave;
    /* closedir() closes the descriptor of the stream, so it needs its own */
    const int fdScan = openat(fd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);

    if (fdScan == -1) return -1;
    if ((dir = fdopendir(fdScan)) == NULL) {
        eSave = errno;
        close(fdScan);
        errno = eSave;
        return -1;
    }
    while (1) {
        errno = 0; /* tells the end of the directory from an error */
        if ((de = readdir(dir)) == NULL) break;
        if (strcmp(de->d_name, ".") != 0 && strcmp(de->d_name, "..") != 0) {
            errno = ENOTEMPTY;
            break;
        }
    }
    eSave = errno;
    closedir(dir);
    errno = eSave;
    return (eSave == 0) ? 0 : -1;
}

/* chownNewDir() for a directory that we may not read, because the umask removed
 * the read permission of the owner. It is opened without read access, made
 * readable for the check and set back to its mode before its owner is changed.
 * An O_PATH descriptor does not support fchmod(), but the /proc link of that
 * descriptor refers to the very directory, not to whatever has its name now.
 * Without /proc, the directory cannot be checked, and nothing is changed.
 */
static int chownUnreadableDir(const int fdParent, const char *const name, const uid_t uid, const gid_t gid) {
#if defined(O_PATH) && defined(__linux__)
    struct stat sb;
    char procPath[sizeof("/proc/self/fd/") + 3 * sizeof(int)];
    int eSave;
    int fd = -1;
    int bReadable = 0;
    const int fdPath = openat(fdParent, name, O_PATH | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);

    if (fdPath == -1) return -1;
    if (fstat(fdPath, &sb) != 0) goto fail;
    if (sb.st_uid != geteuid()) {
        errno = EPERM;
        goto fail;
    }
    snprintf(procPath, sizeof(procPath), "/proc/self/fd/%d", fdPath);
    if (chmod(procPath, (sb.st_mode & 07777) | S_IRUSR) != 0) goto fail;
    bReadable = 1;
    if ((fd = openat(fdPath, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC)) == -1) goto fail;
    if (chkDirEmpty(fd) != 0) goto fail;
    if (fchmod(fd, sb.st_mode & 07777) != 0) goto fail;
    bReadable = 0;
    if (fchown(fd, uid, gid) != 0) goto fail;
    close(fdPath);
    return fd;

fail:
    eSave = errno;
    if (bReadable) (void)chmod(procPath, sb.st_mode & 07777);
    if (fd != -1) close(fd);
    close(fdPath);
    errno = eSave;
    return -1;
#else
    (void)fdParent;
    (void)name;
    (void)uid;
    (void)gid;
    errno = EACCES;
    return -1;
#endif
}

/* Set the owner of directory "name", which we have just created inside the
 * directory fdParent refers to. A plain chown() follows symbolic links, so
 * whoever may write to that parent could exchange the new directory for a link
 * and have us give away the link's target. We therefore open the entry without
 * following links and change the owner via the descriptor. Another directory
 * can be moved to the name as well, and mkdir() gives us no handle on what it
 * created. So the owner is only changed if the directory looks like a new one:
 * it belongs to us and is empty. Such a directory is of no use to an account
 * that may replace the entries of the parent anyway.
 * Reading the directory needs read permission. If "mode" does not grant it to
 * the owner, the caller must have added S_IRUSR when it created the directory;
 * the bit is removed here again, before the owner is changed.
 * A umask can remove the bit as well. Without root rights the directory cannot
 * be read then, see chownUnreadableDir().
 * Returns the open directory on success, -1 otherwise (errno is set).
 */
static int chownNewDir(
    const int fdParent, const char *const name, const mode_t mode, const uid_t uid, const gid_t gid) {
    struct stat sb;
    int eSave;
    const int fd = openat(fdParent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);

    if (fd == -1) return (errno == EACCES) ? chownUnreadableDir(fdParent, name, uid, gid) : -1;
    if (fstat(fd, &sb) != 0) goto fail;
    if (sb.st_uid != geteuid()) {
        errno = EPERM;
        goto fail;
    }
    if (chkDirEmpty(fd) != 0) goto fail;
    if ((mode & S_IRUSR) == 0 && fchmod(fd, sb.st_mode & 07777 & ~S_IRUSR) != 0) goto fail;
    if (fchown(fd, uid, gid) != 0) goto fail;
    return fd;

fail:
    eSave = errno;
    close(fd);
    errno = eSave;
    return -1;
}

/* The functions below open a path one component at a time, so that we can
 * decide for each symbolic link whether to follow it. Whoever may write to a
 * directory can put a link there and so choose where our own file system
 * access goes. If we run as root, that must not be in the hands of another
 * account: openTrustedLinks() only follows links that belong to root. The kernel does the same
 * for /tmp (fs.protected_symlinks), but not for other directories.
 * There is a second rule for reading files that other accounts provide, see
 * openLinksByOwner(). There, a link of another account is also followed if that
 * account owns what the link points to.
 *
 * Concurrency & Locking: the functions keep their state on the stack of the
 * caller and take no lock, so several threads may call them at the same time.
 * The only shared variable is bHaveOpenat2. It is set once via pthread_once()
 * and only read afterwards.
 */
#define MAX_LINKS_FOLLOWED 16 /* each level of nested links needs stack space */

/* state of one walk along a path */
typedef struct linkWalk_s {
    int nLinks; /* number of links followed so far */
    int bOwnerRule; /* 0: only links of root are followed; 1: the rule of openLinksByOwner() applies */
    linkInfo_t *info; /* describes the link that was the reason to refuse the path */
    int bViaForeign; /* the current directory was reached via a link of another account (owner rule) */
    struct stat sbVia; /* that link and its path */
    char viaName[sizeof(((linkInfo_t *)NULL)->name)];
} linkWalk_t;

static int walkDirs(int fdStart, const char *path, int bOwnerChecked, linkWalk_t *walk);

/* Check if a link is one of the special ones in /proc, for example
 * /proc/self/fd/1 (/dev/stdout points there). Their text is not a path, so only
 * the kernel can follow them. Only the kernel creates them, too.
 */
static int isKernelLink(const int fdDir ATTR_UNUSED) {
#ifdef __linux__
    struct statfs sfs;
    return fstatfs(fdDir, &sfs) == 0 && sfs.f_type == PROC_SUPER_MAGIC;
#else
    return 0;
#endif
}

#ifndef O_PATH
    #ifdef __APPLE__
        #define LINK_CTIM st_ctimespec
    #else
        #define LINK_CTIM st_ctim
    #endif
#endif

/* Get the path of entry "name" in directory fdDir for messages. */
static void getEntryPath(const int fdDir ATTR_UNUSED, const char *const name, char *const buf, const size_t lenBuf) {
#ifdef __linux__
    char procName[64];
    char dir[MAXFNAME + 1];
    snprintf(procName, sizeof(procName), "/proc/self/fd/%d", fdDir);
    const ssize_t n = readlink(procName, dir, sizeof(dir) - 1);
    if (n > 0 && dir[0] == '/') {
        dir[n] = '\0';
        if (snprintf(buf, lenBuf, "%s%s%s", dir, (n == 1) ? "" : "/", name) < (int)lenBuf) return;
    }
#endif
    snprintf(buf, lenBuf, "%s", name);
}

/* Remember which link was the reason to refuse a path, so that the caller can
 * report it. name is its path, see getEntryPath(). sbTarget is NULL if the
 * target does not matter.
 */
static void refuseLink(linkInfo_t *const info,
                       const char *const name,
                       const struct stat *const sbLink,
                       const struct stat *const sbTarget) {
    info->bRefused = 1;
    snprintf(info->name, sizeof(info->name), "%s", name);
    info->sbLink = *sbLink;
    info->bTargetOwner = (sbTarget != NULL);
    info->targetOwner = (sbTarget != NULL) ? sbTarget->st_uid : 0;
    errno = EPERM;
}

/* Read the link "name" inside fdDir if it may be followed. Owner and text are
 * taken from the same link, even if somebody exchanges it meanwhile.
 * A link with more than one name is refused, because an account can add a name
 * for a link of root, or of another account, inside its own directory if
 * fs.protected_hardlinks is off.
 * Under the owner rule, a link of another account is no error here. Its status
 * is returned in psb, and the caller must compare the owner with the target.
 * Returns 0 if the link can be followed, 1 if the caller must check the owner of
 * the target, -1 otherwise (errno is set).
 */
static int readTrustedLink(const int fdDir,
                           const char *const name,
                           char *const buf,
                           const size_t lenBuf,
                           linkWalk_t *const walk,
                           struct stat *const psb) {
    struct stat sb;
    ssize_t n;

    if (++walk->nLinks > MAX_LINKS_FOLLOWED) {
        errno = ELOOP;
        return -1;
    }
#ifdef O_PATH
    const int fd = openat(fdDir, name, O_PATH | O_NOFOLLOW | O_CLOEXEC);
    if (fd == -1) return -1;
    n = -1;
    if (fstat(fd, &sb) == 0) {
        if (S_ISLNK(sb.st_mode)) {
            n = readlinkat(fd, "", buf, lenBuf);
        } else {
            errno = ELOOP; /* it was a link a moment ago: exchanged */
        }
    }
    const int eSave = errno;
    close(fd);
    errno = eSave;
#else
    struct stat sbAfter;
    if (fstatat(fdDir, name, &sb, AT_SYMLINK_NOFOLLOW) != 0) return -1;
    if (!S_ISLNK(sb.st_mode)) {
        errno = ELOOP;
        return -1;
    }
    n = readlinkat(fdDir, name, buf, lenBuf);
    if (n >= 0) {
        if (fstatat(fdDir, name, &sbAfter, AT_SYMLINK_NOFOLLOW) != 0) return -1;
        /* Renaming a link away and back changes its ctime, but often within the
         * same second. So the nanoseconds must match, too. */
        if (sb.st_dev != sbAfter.st_dev || sb.st_ino != sbAfter.st_ino || sb.st_uid != sbAfter.st_uid ||
            sb.LINK_CTIM.tv_sec != sbAfter.LINK_CTIM.tv_sec || sb.LINK_CTIM.tv_nsec != sbAfter.LINK_CTIM.tv_nsec) {
            errno = ELOOP;
            return -1;
        }
    }
#endif
    if (n < 0) return -1;
    if (n == 0 || (size_t)n >= lenBuf) {
        errno = ENAMETOOLONG;
        return -1;
    }
    buf[n] = '\0';
    *psb = sb;
    const int bForeign = sb.st_uid != 0 && sb.st_uid != geteuid();
    if (sb.st_nlink > 1 || (bForeign && !walk->bOwnerRule)) {
        char linkPath[sizeof(walk->info->name)];
        getEntryPath(fdDir, name, linkPath, sizeof(linkPath));
        refuseLink(walk->info, linkPath, &sb, NULL);
        return -1;
    }
    return bForeign;
}

/* Open directory "name" inside fdDir as anchor for the next component. */
static int openDirTrusted(const int fdDir, const char *const name, const int bOwnerChecked, linkWalk_t *const walk) {
    char target[MAXFNAME + 1];
    const int fd = openat(fdDir, name, DIR_ANCHOR_FLAGS | O_NOFOLLOW);

    /* for a link, the error is ELOOP or ENOTDIR (Linux), or EMLINK (FreeBSD) */
    if (fd != -1 || (errno != ELOOP && errno != ENOTDIR && errno != EMLINK)) return fd;
    if (isKernelLink(fdDir)) return openat(fdDir, name, DIR_ANCHOR_FLAGS);
    const int eOpen = errno;
    struct stat sb;
    if (fstatat(fdDir, name, &sb, AT_SYMLINK_NOFOLLOW) == 0 && !S_ISLNK(sb.st_mode)) {
        errno = eOpen;
        return -1;
    }
    struct stat sbLink;
    const int r = readTrustedLink(fdDir, name, target, sizeof(target), walk, &sbLink);
    if (r == -1) return -1;
    const int bViaForeign = walk->bViaForeign;
    const int fdTarget = walkDirs(fdDir, target, bOwnerChecked || r == 1, walk);
    /* An absolute target resets this for its own text only: the other account has
     * also selected which link we find here. */
    if (bViaForeign) walk->bViaForeign = 1;
    if (r == 1 && fdTarget != -1) {
        const int rStat = fstat(fdTarget, &sb);
        if (rStat != 0 || sb.st_uid != sbLink.st_uid) {
            const int eSave = errno;
            close(fdTarget);
            errno = eSave;
            if (rStat == 0) {
                char linkPath[sizeof(walk->info->name)];
                getEntryPath(fdDir, name, linkPath, sizeof(linkPath));
                refuseLink(walk->info, linkPath, &sbLink, &sb);
            }
            return -1;
        }
        walk->bViaForeign = 1;
        walk->sbVia = sbLink;
        getEntryPath(fdDir, name, walk->viaName, sizeof(walk->viaName));
    }
    return fdTarget;
}

/* Refuse ".." after a link that was followed only because its owner also owns
 * the target: the owner decides where the target is, and its parent directory
 * can belong to anybody. There is no risk if bOwnerChecked is set. Then the path
 * is the text of another such link, and the owner of its result is checked.
 */
static int isParentRefused(const char *const name, const int bOwnerChecked, linkWalk_t *const walk) {
    if (bOwnerChecked || !walk->bViaForeign || strcmp(name, "..") != 0) return 0;
    refuseLink(walk->info, walk->viaName, &walk->sbVia, NULL);
    walk->info->bParentDir = 1;
    return 1;
}

/* Open the directory "path", relative to fdStart if it does not begin with a
 * slash. fdStart stays open. bOwnerChecked tells that the caller compares the
 * owner of the result with the owner of a link. Returns a new descriptor or -1 (errno is set).
 */
static int walkDirs(const int fdStart, const char *path, const int bOwnerChecked, linkWalk_t *const walk) {
    char name[NAME_MAX + 1];
    if (*path == '/') walk->bViaForeign = 0; /* the links followed so far do not matter for this text */
    int fdDir = openat(fdStart, (*path == '/') ? "/" : ".", DIR_ANCHOR_FLAGS);

    while (fdDir != -1) {
        while (*path == '/') ++path;
        if (*path == '\0') break;
        const size_t len = strcspn(path, "/");
        if (len >= sizeof(name)) {
            close(fdDir);
            errno = ENAMETOOLONG;
            return -1;
        }
        memcpy(name, path, len);
        name[len] = '\0';
        path += len;
        const int fdNext =
            isParentRefused(name, bOwnerChecked, walk) ? -1 : openDirTrusted(fdDir, name, bOwnerChecked, walk);
        const int eSave = errno;
        close(fdDir);
        errno = eSave;
        fdDir = fdNext;
    }
    return fdDir;
}

#if defined(__linux__) && defined(RESOLVE_NO_SYMLINKS)
/* set once by chkOpenat2(): the kernel lets us use openat2() */
static int bHaveOpenat2 = 0;
static pthread_once_t openat2Once = PTHREAD_ONCE_INIT;

/* Check if openat2() can be used. It is missing in older kernels (ENOSYS), and
 * seccomp filters of containers or of systemd can refuse it with any error
 * code. An empty path never opens anything: a working openat2() reports
 * ENOENT for it, so every other result means that we must do without it.
 */
static void chkOpenat2(void) {
    struct open_how how = {.flags = O_RDONLY | O_CLOEXEC, .resolve = RESOLVE_NO_SYMLINKS};
    const long r = syscall(SYS_openat2, AT_FDCWD, "", &how, sizeof(how));

    bHaveOpenat2 = (r == -1 && errno == ENOENT);
    if (r >= 0) close((int)r);
}
#endif

/* Open a path and decide for each link if it is followed. bOwnerRule selects
 * the rule, see linkWalk_t. If bFindOnly is set, the path is not opened. This
 * only tells via info if it would be refused because of a link.
 */
static int openCheckLinks(const char *const path,
                          const int flags,
                          const mode_t mode,
                          const int bOwnerRule,
                          const int bFindOnly,
                          const int bUseOpenat2,
                          linkInfo_t *const info) {
    char work[MAXFNAME + 1];
    linkWalk_t walk = {.nLinks = 0, .bOwnerRule = bOwnerRule, .info = info, .bViaForeign = 0};
    struct stat sbForeign; /* status of a link in the last component whose owner the target must have */
    struct stat sb;
    char foreignName[sizeof(info->name)] = "";
    int bForeign = 0;
    int fd = -1;
    int eSave;

    (void)bUseOpenat2;
#if defined(__linux__) && defined(RESOLVE_NO_SYMLINKS)
    /* Most paths contain no link at all. Let the kernel check that: it costs one
     * system call instead of two per component. Go component by component if there
     * is a link, or if openat2() does not work here. It also checks its arguments
     * more strictly than open(), which is no reason to fail.
     */
    if (bUseOpenat2) pthread_once(&openat2Once, chkOpenat2);
    if (bUseOpenat2 && bHaveOpenat2) {
        struct open_how how = {
            .flags = (unsigned)flags, .mode = (flags & O_CREAT) ? (mode & 07777) : 0, .resolve = RESOLVE_NO_SYMLINKS};
        fd = (int)syscall(SYS_openat2, AT_FDCWD, path, &how, sizeof(how));
        if (fd != -1) return fd;
        if (errno != ELOOP && errno != ENOSYS && errno != EPERM && errno != EINVAL && errno != EAGAIN) return -1;
    }
#endif
    if (strlen(path) >= sizeof(work)) {
        errno = ENAMETOOLONG;
        return -1;
    }
    strcpy(work, path);
    int fdDir = open(".", DIR_ANCHOR_FLAGS);
    while (fdDir != -1) {
        char *const slash = strrchr(work, '/');
        const char *const base = (slash == NULL) ? work : slash + 1;
        if (slash != NULL) {
            /* keep the slash: it is what makes "/file" absolute */
            char dir[MAXFNAME + 1];
            const size_t lenDir = (size_t)(base - work);
            memcpy(dir, work, lenDir);
            dir[lenDir] = '\0';
            const int fdNext = walkDirs(fdDir, dir, bForeign, &walk);
            eSave = errno;
            close(fdDir);
            errno = eSave;
            fdDir = fdNext;
            if (fdDir == -1) break;
        }
        if (*base == '\0') {
            /* The path ends with a slash, so it names the directory that we have just reached. */
            if (flags & O_CREAT) {
                errno = EISDIR;
            } else if (!bFindOnly) {
                fd = openat(fdDir, ".", flags | O_DIRECTORY);
            }
            break;
        }
        if (isParentRefused(base, bForeign, &walk)) break;
        /* Do not even open a target that belongs to somebody else: this can have side effects for devices. */
        if (bForeign && fstatat(fdDir, base, &sb, AT_SYMLINK_NOFOLLOW) == 0 && !S_ISLNK(sb.st_mode) &&
            sb.st_uid != sbForeign.st_uid) {
            refuseLink(info, foreignName, &sbForeign, &sb);
            break;
        }
        if (bFindOnly) {
            if (fstatat(fdDir, base, &sb, AT_SYMLINK_NOFOLLOW) != 0 || !S_ISLNK(sb.st_mode) || isKernelLink(fdDir))
                break;
        } else {
            fd = openat(fdDir, base, flags | O_NOFOLLOW, mode);
        }
        if (fd != -1 || (!bFindOnly && ((flags & O_NOFOLLOW) || (errno != ELOOP && errno != EMLINK)))) break;
        if (isKernelLink(fdDir)) {
            fd = openat(fdDir, base, flags, mode);
            break;
        }
        char target[MAXFNAME + 1];
        struct stat sbLink;
        const int r = readTrustedLink(fdDir, base, target, sizeof(target), &walk, &sbLink);
        if (r == -1) break;
        if (r == 1) {
            if (bForeign && sbLink.st_uid != sbForeign.st_uid) { /* the target cannot belong to both */
                refuseLink(info, foreignName, &sbForeign, &sbLink);
                break;
            }
            bForeign = 1;
            sbForeign = sbLink;
            getEntryPath(fdDir, base, foreignName, sizeof(foreignName));
        }
        strcpy(work, target);
    }
    eSave = errno;
    if (fdDir != -1) close(fdDir);
    if (bForeign && fd != -1) {
        const int rStat = fstat(fd, &sb);
        if (rStat != 0 || sb.st_uid != sbForeign.st_uid) {
            eSave = errno;
            close(fd);
            fd = -1;
            if (rStat == 0) {
                refuseLink(info, foreignName, &sbForeign, &sb);
                eSave = errno;
            }
        } else {
            info->bOwnerRequired = 1;
            info->ownerRequired = sbForeign.st_uid;
        }
    }
    errno = eSave;
    return fd;
}

/* Like open(), but if we run as root, symbolic links anywhere in the path are
 * only followed if they belong to root. O_NOFOLLOW in flags still refuses every
 * link in the last component. If we do not run as root, this is just open().
 * If a link is the reason for a failure, errno is EPERM. Nothing is logged here,
 * use findForeignLink() to find out which link it was.
 */
int openTrustedLinks(const char *const path, const int flags, const mode_t mode) {
    linkInfo_t info;
    if (geteuid() != 0) return open(path, flags, mode);
    memset(&info, 0, sizeof(info));
    return openCheckLinks(path, flags, mode, 0, 0, 1, &info);
}

/* Open an existing file or directory that other accounts may have provided, so
 * that nobody can make us read what they do not own by means of a link. A
 * symbolic link anywhere in the path is followed only if it belongs to root, to
 * the user we run as, or to the owner of what it points to. This applies to
 * every user we run as, because the log user often may read more than others.
 * If a link is the reason for a failure, errno is EPERM and info->bRefused is
 * set together with the data of the link. Nothing is logged here.
 * If info->bOwnerRequired is set on success, a link in the last component was
 * followed only because its owner also owns the file.
 */
int openLinksByOwner(const char *const path, const int flags, linkInfo_t *const info) {
    memset(info, 0, sizeof(*info));
    return openCheckLinks(path, flags & ~O_CREAT, 0, 1, 0, 1, info);
}

/* Check if a path contains a symbolic link that openLinksByOwner() (bOwnerRule
 * set) or openTrustedLinks() would not follow. The file is not opened and need
 * not exist. Returns 1 if there is such a link, described in info, else 0.
 * Set bUseOpenat2 only if links are refused, so that the path is opened with
 * openat2(), too. By default, we must not use it: a system call filter that an
 * administrator has set for an older version could end rsyslogd because of it.
 * This is for messages only. It is no protection, because the link can be
 * exchanged before the path is opened.
 */
int findForeignLink(const char *const path, const int bOwnerRule, const int bUseOpenat2, linkInfo_t *const info) {
    memset(info, 0, sizeof(*info));
#if defined(__linux__) && defined(RESOLVE_NO_SYMLINKS)
    const int flags = O_PATH | O_CLOEXEC;
#else
    const int flags = O_CLOEXEC;
#endif
    const int fd = openCheckLinks(path, flags, 0, bOwnerRule, 1, bUseOpenat2, info);
    if (fd != -1) close(fd);
    return info->bRefused;
}

/* Decide if a message about a link is due. Everybody who may write to a log
 * directory can create any number of links, and the same path is checked again
 * and again. So each link is reported once per user (an action, for example),
 * and the number of messages is limited.
 * delay is the number of seconds for which a link must have been seen before it
 * is reported. Until then, LINK_REPORT_LATER is returned.
 * LINK_REPORT_LAST means: report it and tell that the limit is reached.
 */
linkReportResult_t linkReportCheck(linkReports_t *const reports,
                                   const linkInfo_t *const info,
                                   const void *const user,
                                   const int delay) {
    const struct stat *const sb = &info->sbLink;
    const time_t ttNow = time(NULL);
    int use = -1;

    for (int i = 0; i < LINK_REPORTS_MAX; ++i) {
        const time_t lastSeen = reports->tab[i].lastSeen;
        if (lastSeen != 0 && reports->tab[i].ino == sb->st_ino && reports->tab[i].dev == sb->st_dev &&
            reports->tab[i].ctime == sb->st_ctime && reports->tab[i].targetOwner == info->targetOwner &&
            reports->tab[i].user == user) {
            use = i;
            break;
        }
        /* reuse only what is outdated, so that the entries in use stay */
        if ((lastSeen == 0 || lastSeen + LINK_REPORTS_PERIOD < ttNow) &&
            (use == -1 || lastSeen < reports->tab[use].lastSeen)) {
            use = i;
        }
    }

    if (use != -1) {
        if (reports->tab[use].lastSeen == 0 || reports->tab[use].ino != sb->st_ino ||
            reports->tab[use].dev != sb->st_dev || reports->tab[use].ctime != sb->st_ctime ||
            reports->tab[use].targetOwner != info->targetOwner || reports->tab[use].user != user) {
            reports->tab[use].dev = sb->st_dev;
            reports->tab[use].ino = sb->st_ino;
            reports->tab[use].ctime = sb->st_ctime;
            reports->tab[use].targetOwner = info->targetOwner;
            reports->tab[use].user = user;
            reports->tab[use].firstSeen = ttNow;
            reports->tab[use].bReported = 0;
        }
        reports->tab[use].lastSeen = ttNow;
        if (reports->tab[use].bReported) return LINK_REPORT_NO;
        if (ttNow >= reports->tab[use].firstSeen && ttNow - reports->tab[use].firstSeen < delay) {
            return LINK_REPORT_LATER;
        }
    }

    if (ttNow < reports->periodStart || ttNow - reports->periodStart >= LINK_REPORTS_PERIOD) {
        reports->periodStart = ttNow;
        reports->nMsgs = 0;
    }
    if (reports->nMsgs >= LINK_REPORTS_MSGS) return LINK_REPORT_NO;
    ++reports->nMsgs;
    if (use != -1) reports->tab[use].bReported = 1;
    return (reports->nMsgs == LINK_REPORTS_MSGS) ? LINK_REPORT_LAST : LINK_REPORT_YES;
}

static int real_makeFileParentDirs(const uchar *const szFile,
                                   const size_t lenFile,
                                   const mode_t mode,
                                   const uid_t uid,
                                   const gid_t gid,
                                   const int bFailOnChownFail,
                                   const int bTrustedLinks) {
    uchar *p;
    uchar *pszWork;
    uchar *pszName; /* the path component we currently work on */
    size_t len;
    int fdParent; /* the directory pszName lives in */
    int fd;
    int eSave;
    int r = -1;
    linkInfo_t info;
    linkWalk_t walk = {.nLinks = 0, .bOwnerRule = 0, .info = &info};
    const int bCheckLinks = bTrustedLinks && geteuid() == 0;
    const int bSetOwner = (uid != (uid_t)-1 || gid != (gid_t)-1);
    /* chownNewDir() must be able to read the directory and restores the mode */
    const mode_t modeCreate = bSetOwner ? (mode | S_IRUSR) : mode;

    assert(szFile != NULL);
    assert(lenFile > 0);

    len = lenFile + 1; /* add one for '\0'-byte */
    if ((pszWork = malloc(len)) == NULL) return -1;
    memcpy(pszWork, szFile, len);
    if ((fdParent = open((*pszWork == '/') ? "/" : ".", DIR_ANCHOR_FLAGS)) == -1) goto done;
    pszName = pszWork;
    for (p = pszWork; *p; p++)
        if (*p == '/') {
            /* temporarily terminate string, create dir and go on */
            *p = '\0';
            if (*pszName != '\0') { /* nothing to do for the root dir and "//" */
                fd = -1;
                if (mkdirat(fdParent, (char *)pszName, modeCreate) == 0) {
                    if (bSetOwner) {
                        /* we need to set owner/group */
                        if ((fd = chownNewDir(fdParent, (char *)pszName, mode, uid, gid)) == -1) {
                            eSave = errno;
                            LogError(eSave, RS_RET_DIR_CHOWN_ERROR, "chown for directory '%s' failed", pszWork);
                            if (bFailOnChownFail) {
                                /* ignore if configured to do so */
                                errno = eSave;
                                goto done;
                            }
                        }
                    }
                } else if (errno != EEXIST) {
                    /* EEXIST is ok, means this component exists */
                    goto done;
                }
                if (fd == -1) {
                    fd = bCheckLinks ? openDirTrusted(fdParent, (char *)pszName, 0, &walk)
                                     : openat(fdParent, (char *)pszName, DIR_ANCHOR_FLAGS);
                    if (fd == -1) goto done;
                }
                close(fdParent);
                fdParent = fd;
            }
            *p = '/';
            pszName = p + 1;
        }
    r = 0;

done:
    eSave = errno;
    if (fdParent != -1) close(fdParent);
    free(pszWork);
    errno = eSave;
    return r;
}
/* note: this small function is the stub for the brain-dead POSIX cancel handling
 * If bTrustedLinks is set, links are only followed as in openTrustedLinks().
 */
int makeFileParentDirs(const uchar *const szFile,
                       const size_t lenFile,
                       const mode_t mode,
                       const uid_t uid,
                       const gid_t gid,
                       const int bFailOnChownFail,
                       const int bTrustedLinks) {
    static pthread_mutex_t mutParentDir = PTHREAD_MUTEX_INITIALIZER;
    int r; /* needs to be declared OUTSIDE of pthread_cleanup... macros! */
    pthread_mutex_lock(&mutParentDir);
    pthread_cleanup_push(mutexCancelCleanup, &mutParentDir);

    r = real_makeFileParentDirs(szFile, lenFile, mode, uid, gid, bFailOnChownFail, bTrustedLinks);

    pthread_mutex_unlock(&mutParentDir);
    pthread_cleanup_pop(0);
    return r;
}


/**
 * @brief Execute a program with up to two optional arguments.
 *
 * This helper forks and then execs `program`. In the child process it resets
 * signal handlers, clears the blocked signal mask and cancels pending alarms.
 * That behavior is intentional to avoid inheriting rsyslogd signal handling
 * into the external command.
 *
 * Arguments are optional and passed as-is (no shell parsing). If @p arg1 is
 * NULL and @p arg2 is non-NULL, @p arg2 is shifted into the first argument
 * position so callers can pass either only arg2 or both without extra logic.
 *
 * If bWait is set, the parent will wait for the child to exit and record
 * its status via glblReportChildProcessExit(). If not set, the child is
 * allowed to continue independently.
 *
 * @param program Executable name/path to run.
 * @param bWait If non-zero, wait for the child to exit before returning.
 * @param arg1 Optional first argument (may be NULL).
 * @param arg2 Optional second argument (may be NULL).
 * @return Child PID on success, 0 on fork failure (errno set).
 */
int execProg(uchar *program, int bWait, uchar *arg1, uchar *arg2) {
    int pid;
    int sig;
    struct sigaction sigAct;
    char *exec_argv[4];
    /* fallback limit for closing descriptors in the child, computed before
     * forking (sysconf is not async-signal-safe). Capped like omprog, as
     * nofile limits can be huge in containers and the parent waits. */
    const long openMax = sysconf(_SC_OPEN_MAX);
    const int fdLimit = openMax > 0 && openMax < 65536 ? (int)openMax : 65536;
    int argc = 1;

    exec_argv[0] = (char *)program;
    if (arg1 == NULL && arg2 != NULL) {
        arg1 = arg2;
        arg2 = NULL;
    }
    if (arg1 != NULL) exec_argv[argc++] = (char *)arg1;
    if (arg2 != NULL) exec_argv[argc++] = (char *)arg2;
    exec_argv[argc] = NULL;

    dbgprintf("exec program '%s' with %d args\n", program, argc - 1);
    pid = fork();
    if (pid < 0) {
        return 0;
    }

    if (pid) { /* Parent */
        if (bWait) {
            /* waitpid will fail with errno == ECHILD if the child process has already
               been reaped by the rsyslogd main loop (see rsyslogd.c) */
            int status;
            if (waitpid(pid, &status, 0) == pid) {
                glblReportChildProcessExit(runConf, program, pid, status);
            } else if (errno != ECHILD) {
                /* we do not use logerror(), because
                 * that might bring us into an endless
                 * loop. At some time, we may
                 * reconsider this behaviour.
                 */
                dbgprintf("could not wait on child after executing '%s'", (char *)program);
            }
        }
        return pid;
    }
    /* Child */
    alarm(0); /* create a clean environment before we exec the real child */

    memset(&sigAct, 0, sizeof(sigAct));
    sigemptyset(&sigAct.sa_mask);
    sigAct.sa_handler = SIG_DFL;

    for (sig = 1; sig < NSIG; ++sig) sigaction(sig, &sigAct, NULL);
#ifdef HAVE_CLOSE_RANGE
    if (close_range(3, ~0U, 0) != 0)
#endif
    {
        /* Commands use standard input, output and error only. */
        for (int fd = 3; fd < fdLimit; ++fd) (void)close(fd);
    }
    if (sigprocmask(SIG_SETMASK, &sigAct.sa_mask, NULL) != 0) _exit(126);

    execvp((char *)program, exec_argv);
    /* In the long term, it's a good idea to implement some enhanced error
     * checking here. However, it can not easily be done. For starters, we
     * may run into endless loops if we log to syslog. The next problem is
     * that output is typically not seen by the user. For the time being,
     * we use no error reporting, which is quite consitent with the old
     * system() way of doing things. rgerhards, 2007-07-20
     */
    perror("exec");
    fprintf(stderr, "exec program was '%s'\n", program);
    exit(1); /* not much we can do in this case */
}


/* skip over whitespace in a standard C string. The
 * provided pointer is advanced to the first non-whitespace
 * charater or the \0 byte, if there is none. It is never
 * moved past the \0.
 */
void skipWhiteSpace(uchar **pp) {
    register uchar *p;

    assert(pp != NULL);
    assert(*pp != NULL);

    p = *pp;
    while (*p && isspace((int)*p)) ++p;
    *pp = p;
}


/* generate a file name from four parts:
 * <directory name>/<name>.<number>
 * If number is negative, it is not used. If any of the strings is
 * NULL, an empty string is used instead. Length must be provided.
 * lNumDigits is the minimum number of digits that lNum should have. This
 * is to pretty-print the file name, e.g. lNum = 3, lNumDigits= 4 will
 * result in "0003" being used inside the file name. Set lNumDigits to 0
 * to use as few space as possible.
 * rgerhards, 2008-01-03
 */
PRAGMA_DIAGNOSTIC_PUSH
PRAGMA_IGNORE_Wformat_nonliteral rsRetVal genFileName(
    uchar **ppName, uchar *pDirName, size_t lenDirName, uchar *pFName, size_t lenFName, int64_t lNum, int lNumDigits) {
    DEFiRet;
    uchar *pName;
    uchar *pNameWork;
    size_t lenName;
    uchar szBuf[128]; /* buffer for number */
    char szFmtBuf[32]; /* buffer for snprintf format */
    size_t lenBuf;

    if (lNum < 0) {
        szBuf[0] = '\0';
        lenBuf = 0;
    } else {
        if (lNumDigits > 0) {
            snprintf(szFmtBuf, sizeof(szFmtBuf), ".%%0%d" PRId64, lNumDigits);
            lenBuf = snprintf((char *)szBuf, sizeof(szBuf), szFmtBuf, lNum);
        } else
            lenBuf = snprintf((char *)szBuf, sizeof(szBuf), ".%" PRId64, lNum);
    }

    lenName = lenDirName + 1 + lenFName + lenBuf + 1; /* last +1 for \0 char! */
    if ((pName = malloc(lenName)) == NULL) ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);

    /* got memory, now construct string */
    memcpy(pName, pDirName, lenDirName);
    pNameWork = pName + lenDirName;
    *pNameWork++ = '/';
    memcpy(pNameWork, pFName, lenFName);
    pNameWork += lenFName;
    if (lenBuf > 0) {
        memcpy(pNameWork, szBuf, lenBuf);
        pNameWork += lenBuf;
    }
    *pNameWork = '\0';

    *ppName = pName;

finalize_it:
    RETiRet;
}
PRAGMA_DIAGNOSTIC_POP

/* get the number of digits required to represent a given number. We use an
 * iterative approach as we do not like to draw in the floating point
 * library just for log(). -- rgerhards, 2008-01-10
 */
int getNumberDigits(long lNum) {
    int iDig;

    if (lNum == 0)
        iDig = 1;
    else
        for (iDig = 0; lNum != 0; ++iDig) lNum /= 10;

    return iDig;
}


/* compute an absolute time timeout suitable for calls to pthread_cond_timedwait()
 * iTimeout is in milliseconds
 * rgerhards, 2008-01-14
 */
rsRetVal timeoutComp(struct timespec *pt, long iTimeout) {
#if _POSIX_TIMERS <= 0
    struct timeval tv;
#endif

    assert(pt != NULL);
    /* compute timeout */

#if _POSIX_TIMERS > 0
    /* this is the "regular" code */
    clock_gettime(CLOCK_REALTIME, pt);
#else
    gettimeofday(&tv, NULL);
    pt->tv_sec = tv.tv_sec;
    pt->tv_nsec = tv.tv_usec * 1000;
#endif
    pt->tv_sec += iTimeout / 1000;
    pt->tv_nsec += (iTimeout % 1000) * 1000000; /* think INTEGER arithmetic! */
    if (pt->tv_nsec > 999999999) { /* overrun? */
        pt->tv_nsec -= 1000000000;
        ++pt->tv_sec;
    }
    return RS_RET_OK; /* so far, this is static... */
}

long long currentTimeMills(void) {
    struct timespec tm;
#if _POSIX_TIMERS <= 0
    struct timeval tv;
#endif

#if _POSIX_TIMERS > 0
    clock_gettime(CLOCK_REALTIME, &tm);
#else
    gettimeofday(&tv, NULL);
    tm.tv_sec = tv.tv_sec;
    tm.tv_nsec = tv.tv_usec * 1000;
#endif

    return ((long long)tm.tv_sec) * 1000 + (tm.tv_nsec / 1000000);
}


/* This function is kind of the reverse of timeoutComp() - it takes an absolute
 * timeout value and computes how far this is in the future. If the value is already
 * in the past, 0 is returned. The return value is in ms.
 * rgerhards, 2008-01-25
 */
long timeoutVal(struct timespec *pt) {
    struct timespec t;
    long iTimeout;
#if _POSIX_TIMERS <= 0
    struct timeval tv;
#endif

    assert(pt != NULL);
    /* compute timeout */
#if _POSIX_TIMERS > 0
    /* this is the "regular" code */
    clock_gettime(CLOCK_REALTIME, &t);
#else
    gettimeofday(&tv, NULL);
    t.tv_sec = tv.tv_sec;
    t.tv_nsec = tv.tv_usec * 1000;
#endif
    iTimeout = (pt->tv_nsec - t.tv_nsec) / 1000000;
    iTimeout += (pt->tv_sec - t.tv_sec) * 1000;

    if (iTimeout < 0) iTimeout = 0;

    return iTimeout;
}


/* cancellation cleanup handler - frees provided mutex
 * rgerhards, 2008-01-14
 */
void mutexCancelCleanup(void *arg) {
    assert(arg != NULL);
    d_pthread_mutex_unlock((pthread_mutex_t *)arg);
}


/* rsSleep() - a fairly portable way to to sleep. It
 * will wake up when
 * a) the wake-time is over
 * rgerhards, 2008-01-28
 */
void srSleep(int iSeconds, int iuSeconds) {
    struct timeval tvSelectTimeout;

    tvSelectTimeout.tv_sec = iSeconds;
    tvSelectTimeout.tv_usec = iuSeconds; /* micro seconds */
    select(0, NULL, NULL, NULL, &tvSelectTimeout);
}


/* From varmojfekoj's mail on why he provided rs_strerror_r():
 * There are two problems with strerror_r():
 * I see you've rewritten some of the code which calls it to use only
 * the supplied buffer; unfortunately the GNU implementation sometimes
 * doesn't use the buffer at all and returns a pointer to some
 * immutable string instead, as noted in the man page.
 *
 * The other problem is that on some systems strerror_r() has a return
 * type of int.
 *
 * So I've written a wrapper function rs_strerror_r(), which should
 * take care of all this and be used instead.
 *
 * Added 2008-01-30
 */
char *rs_strerror_r(int errnum, char *buf, size_t buflen) {
#ifndef HAVE_STRERROR_R
    char *pszErr;
    pszErr = strerror(errnum);
    if (buflen > 0) {
        rs_cstr_copy(buf, pszErr, buflen);
    }
#else
    #ifdef STRERROR_R_CHAR_P
    char *p = strerror_r(errnum, buf, buflen);
    if (p != buf) {
        if (buflen > 0) {
            rs_cstr_copy(buf, p, buflen);
        }
    }
    #else
    strerror_r(errnum, buf, buflen);
    #endif
#endif /* #ifdef __hpux */
    return buf;
}


/*  Decode a symbolic name to a numeric value */
int decodeSyslogName(uchar *name, syslogName_t *codetab) {
    register syslogName_t *c;
    register uchar *p;
    char *end = NULL;
    long val;
    uchar buf[80];

    assert(name != NULL);
    assert(codetab != NULL);

    DBGPRINTF("symbolic name: %s", name);
    if (isdigit((int)*name)) {
        DBGPRINTF("\n");
        errno = 0;
        val = strtol((char *)name, &end, 10);
        if (errno != 0 || end == (char *)name || *end != '\0' || val < INT_MIN || val > INT_MAX) {
            return -1;
        }
        return (int)val;
    }
    u_cstr_copy(buf, name, sizeof(buf));
    for (p = buf; *p; p++) {
        if (isupper((int)*p)) *p = tolower((int)*p);
    }
    for (c = codetab; c->c_name; c++) {
        if (!strcmp((char *)buf, (char *)c->c_name)) {
            DBGPRINTF(" ==> %d\n", c->c_val);
            return (c->c_val);
        }
    }
    DBGPRINTF("\n");
    return (-1);
}


/**
 * getSubString
 *
 * Copy a string byte by byte until the occurrence
 * of a given separator.
 *
 * \param ppSrc		Pointer to a pointer of the source array of characters. If a
            separator detected the Pointer points to the next char after the
            separator. Except if the end of the string is dedected ('\n').
            Then it points to the terminator char.
 * \param pDst		Pointer to the destination array of characters. Here the substing
            will be stored.
 * \param DstSize	Maximum numbers of characters to store.
 * \param cSep		Separator char.
 * \ret int		Returns 0 if no error occurred.
 *
 * rgerhards, 2008-02-12: some notes are due... I will once again fix this function, this time
 * so that it treats ' ' as a request for whitespace. But in general, the function and its callers
 * should be changed over time, this is not really very good code...
 */
int getSubString(uchar **ppSrc, char *pDst, size_t DstSize, char cSep) {
    uchar *pSrc = *ppSrc;
    int iErr = 0; /* 0 = no error, >0 = error */
    while ((cSep == ' ' ? !isspace(*pSrc) : *pSrc != cSep) && *pSrc != '\n' && *pSrc != '\0' && DstSize > 1) {
        *pDst++ = *(pSrc)++;
        DstSize--;
    }
    /* check if the Dst buffer was to small */
    if ((cSep == ' ' ? !isspace(*pSrc) : *pSrc != cSep) && *pSrc != '\n' && *pSrc != '\0') {
        dbgprintf("in getSubString, error Src buffer > Dst buffer\n");
        iErr = 1;
    }
    if (*pSrc == '\0' || *pSrc == '\n')
        /* this line was missing, causing ppSrc to be invalid when it
         * was returned in case of end-of-string. rgerhards 2005-07-29
         */
        *ppSrc = pSrc;
    else
        *ppSrc = pSrc + 1;
    *pDst = '\0';
    return iErr;
}


/* get the size of a file or return appropriate error code. If an error is returned,
 * *pSize content is undefined.
 * rgerhards, 2009-06-12
 */
rsRetVal getFileSize(uchar *pszName, off_t *pSize) {
    int ret;
    struct stat statBuf;
    DEFiRet;

    ret = stat((char *)pszName, &statBuf);
    if (ret == -1) {
        switch (errno) {
            case EACCES:
                ABORT_FINALIZE(RS_RET_NO_FILE_ACCESS);
            case ENOTDIR:
            case ENOENT:
                ABORT_FINALIZE(RS_RET_FILE_NOT_FOUND);
            default:
                ABORT_FINALIZE(RS_RET_FILE_NO_STAT);
        }
    }

    *pSize = statBuf.st_size;

finalize_it:
    RETiRet;
}

/* Returns 1 if the given string contains a non-escaped glob(3)
 * wildcard character and 0 otherwise (or if the string is empty).
 */
int containsGlobWildcard(char *str) {
    char *p;
    if (!str) {
        return 0;
    }
    /* From Linux Programmer's Guide:
     * "A string is a wildcard pattern if it contains one of the characters '?', '*', '{' or '['"
     * "One can remove the special meaning of '?', '*', '{' and '[' by preceding them by a backslash"
     */
    for (p = str; *p != '\0'; p++) {
        if ((*p == '?' || *p == '*' || *p == '[' || *p == '{') && (p == str || *(p - 1) != '\\')) {
            return 1;
        }
    }
    return 0;
}

static void seedRandomInsecureNumber(void) {
    struct timespec t;
    timeoutComp(&t, 0);
    long long x = t.tv_sec * 3 + t.tv_nsec * 2;
    srandom((unsigned int)x);
}

static long int randomInsecureNumber(void) {
    return random();
}

#ifdef OS_LINUX
static int fdURandom = -1;
void seedRandomNumber(void) {
    if (fdURandom >= 0) {
        /* Already opened. */
        return;
    }
    fdURandom = open("/dev/urandom", O_RDONLY);
    if (fdURandom == -1) {
        LogError(errno, RS_RET_IO_ERROR,
                 "failed to seed random number generation,"
                 " will use fallback (open urandom failed)");
        seedRandomInsecureNumber();
    }
}

void seedRandomNumberForChild(void) {
    /* The file descriptor inherited from our parent will have been closed after
     * the fork. Discard this and call seedRandomNumber() to open /dev/urandom
     * again.
     */
    fdURandom = -1;
    seedRandomNumber();
}

long int randomNumber(void) {
    long int ret;
    if (fdURandom >= 0) {
        if (read(fdURandom, &ret, sizeof(long int)) == -1) {
            LogError(errno, RS_RET_IO_ERROR,
                     "failed to generate random number, will"
                     " use fallback (read urandom failed)");
            ret = randomInsecureNumber();
        }
    } else {
        ret = randomInsecureNumber();
    }
    return ret;
}
#else
void seedRandomNumber(void) {
    seedRandomInsecureNumber();
}

void seedRandomNumberForChild(void) {
    seedRandomNumber();
}

long int randomNumber(void) {
    return randomInsecureNumber();
}
#endif


/* process "binary" parameters where this is needed to execute
 * programs (namely mmexternal and omprog).
 * Most importantly, split them into argv[] and get the binary name
 */
rsRetVal ATTR_NONNULL() split_binary_parameters(uchar **const szBinary,
                                                char ***const __restrict__ aParams,
                                                int *const iParams,
                                                es_str_t *const param_binary) {
    es_size_t iCnt;
    es_size_t iStr;
    int iPrm;
    es_str_t *estrParams = NULL;
    es_str_t *estrBinary = param_binary;
    es_str_t *estrTmp = NULL;
    uchar *c;
    int bInQuotes;
    DEFiRet;
    assert(iParams != NULL);
    assert(param_binary != NULL);

    /* Search for end of binary name */
    c = es_getBufAddr(param_binary);
    iCnt = 0;
    while (iCnt < es_strlen(param_binary)) {
        if (c[iCnt] == ' ') {
            /* Split binary name from parameters */
            estrBinary = es_newStrFromSubStr(param_binary, 0, iCnt);
            estrParams = es_newStrFromSubStr(param_binary, iCnt + 1, es_strlen(param_binary));
            break;
        }
        iCnt++;
    }
    *szBinary = (uchar *)es_str2cstr(estrBinary, NULL);
    DBGPRINTF("szBinary = '%s'\n", *szBinary);

    *iParams = 1; /* we always have argv[0] */
    /* count size of argv[] */
    if (estrParams != NULL) {
        (*iParams)++; /* last parameter is not counted in loop below! */
        if (Debug) {
            char *params = es_str2cstr(estrParams, NULL);
            dbgprintf("szParams = '%s'\n", params);
            free(params);
        }
        c = es_getBufAddr(estrParams);
        for (iCnt = 0; iCnt < es_strlen(estrParams); ++iCnt) {
            if (c[iCnt] == ' ' && c[iCnt - 1] != '\\') (*iParams)++;
        }
    }
    DBGPRINTF("iParams %d (+1 for NULL terminator)\n", *iParams);

    /* create argv[] */
    CHKmalloc(*aParams = calloc(*iParams + 1, sizeof(char *)));
    iPrm = 0;
    bInQuotes = FALSE;
    /* Set first parameter to binary */
    (*aParams)[iPrm] = strdup((char *)*szBinary);
    iPrm++;
    if (estrParams != NULL) {
        iCnt = iStr = 0;
        c = es_getBufAddr(estrParams); /* Reset to beginning */
        while (iCnt < es_strlen(estrParams)) {
            if (c[iCnt] == '"' && iCnt == iStr && !bInQuotes) {
                bInQuotes = TRUE;
                iStr++;
            } else {
                int bEOL = iCnt + 1 == es_strlen(estrParams);
                int bSpace = c[iCnt] == ' ';
                int bQuoteEnd = bInQuotes && ((bSpace && c[iCnt - 1] == '"') || (c[iCnt] == '"' && bEOL));
                if (bEOL || bQuoteEnd || (bSpace && !bInQuotes)) {
                    int iSubCnt = iCnt - iStr;
                    if (bEOL) iSubCnt++;
                    if (bQuoteEnd) iSubCnt--;
                    estrTmp = es_newStrFromSubStr(estrParams, iStr, iSubCnt);
                }

                if (bQuoteEnd) bInQuotes = FALSE;
            }

            if (estrTmp != NULL) {
                (*aParams)[iPrm] = es_str2cstr(estrTmp, NULL);
                iStr = iCnt + 1; /* Set new start */
                DBGPRINTF("Param (%d): '%s'\n", iPrm, (*aParams)[iPrm]);
                es_deleteStr(estrTmp);
                estrTmp = NULL;
                iPrm++;
            }
            iCnt++;
        }
    }
    (*aParams)[iPrm] = NULL; /* NULL per argv[] convention */

finalize_it:
    if (estrBinary != param_binary) {
        es_deleteStr(estrBinary);
    }
    if (estrParams != NULL) {
        es_deleteStr(estrParams);
    }
    RETiRet;
}
