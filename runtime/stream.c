/* SPDX-License-Identifier: Apache-2.0 */
/* The serial stream class.
 *
 * A serial stream provides serial data access. In theory, serial streams
 * can be implemented via a number of methods (e.g. files or in-memory
 * streams). In practice, there currently only exist the file type (aka
 * "driver").
 *
 * File begun on 2008-01-09 by RGerhards
 * Large modifications in 2009-06 to support using it with omfile, including zip writer.
 * Note that this file obtains the zlib wrapper object is needed, but it never frees it
 * again. While this sounds like a leak (and one may argue it actually is), there is no
 * harm associated with that. The reason is that strm is a core object, so it is terminated
 * only when rsyslogd exists. As we could only release on termination (or else bear more
 * overhead for keeping track of how many users we have), not releasing zlibw is OK, because
 * it will be released when rsyslogd terminates. We may want to revisit this decision if
 * it turns out to be problematic. Then, we need to quasi-refcount the number of accesses
 * to the object.
 *
 * Copyright 2008-2026 Rainer Gerhards and Adiscon GmbH.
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

/* Concurrency & Locking
 *
 * Without bAsyncWrite a stream has no lock: the caller must make sure that
 * only one thread uses it at a time.
 *
 * With bAsyncWrite, strmConstructFinalize() starts one writer thread.
 * - mut (recursive) protects the buffer ring (iCnt, iEnq, iDeq, asyncBuf
 *   slots), bFlushNow, bStopWriter and bSizeLimitReached. notEmpty wakes the
 *   writer; notFull and isEmpty wake the producer.
 * - The writer drops mut while it writes a buffer. Until it has taken mut
 *   again and decremented iCnt, it alone uses fd, iCurrOffs and the
 *   compression and encryption state. Other threads must wait for iCnt == 0
 *   (strmWaitAsyncWriterDone()) before they touch these.
 * - Closing the stream for good stops and joins the writer, which leaves mut
 *   unlocked. After that no other thread uses the stream.
 */
#include "config.h"

#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <signal.h>
#include <pthread.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h> /* required for HP UX */
#include <errno.h>
#include <pthread.h>
#include <poll.h>
#ifdef HAVE_SYS_PRCTL_H
    #include <sys/prctl.h>
#endif

#include "rsyslog.h"
#include "stringbuf.h"
#include "srUtils.h"
#include "obj.h"
#include "stream.h"
#include "unicode-helper.h"
#include "module-template.h"
#include "errmsg.h"
#include "zstdw.h"
#include "cryprov.h"
#include "datetime.h"
#include "rsconf.h"

/* some platforms do not have large file support :( */
#ifndef O_LARGEFILE
    #define O_LARGEFILE 0
#endif
#ifndef HAVE_LSEEK64
    #define lseek64(fd, offset, whence) lseek(fd, offset, whence)
#endif

/* static data */
DEFobjStaticHelpers;
DEFobjCurrIf(zlibw) DEFobjCurrIf(zstdw)

    /* forward definitions */
    static rsRetVal strmFlushInternal(strm_t *pThis, int bFlushZip);
static rsRetVal strmWrite(strm_t *__restrict__ const pThis, const uchar *__restrict__ const pBuf, const size_t lenBuf);
static rsRetVal strmOpenFile(strm_t *pThis);
static rsRetVal strmCloseFile(strm_t *pThis);
static void strmDrainWrites(strm_t *pThis);
static rsRetVal strmReleaseFile(strm_t *pThis);
static void *asyncWriterThread(void *pPtr);
static rsRetVal doZipWrite(strm_t *pThis, uchar *pBuf, size_t lenBuf, int bFlush);
static rsRetVal doZipFinish(strm_t *pThis);
static rsRetVal strmPhysWrite(strm_t *pThis, uchar *pBuf, size_t lenBuf);
static rsRetVal strmSeekCurrOffs(strm_t *pThis);


/* methods */


/* note: this may return NULL if not line segment is currently set  */
// TODO: due to the cstrFinalize() this is not totally clean, albeit for our
// current use case it does not hurt -- refactor! rgerhards, 2018-03-27
const uchar *ATTR_NONNULL() strmGetPrevLineSegment(strm_t *const pThis) {
    const uchar *ret = NULL;
    if (pThis->prevLineSegment != NULL) {
        cstrFinalize(pThis->prevLineSegment);
        ret = rsCStrGetSzStrNoNULL(pThis->prevLineSegment);
    }
    return ret;
}
/* note: this may return NULL if not line segment is currently set  */
// TODO: due to the cstrFinalize() this is not totally clean, albeit for our
// current use case it does not hurt -- refactor! rgerhards, 2018-03-27
const uchar *ATTR_NONNULL() strmGetPrevMsgSegment(strm_t *const pThis) {
    const uchar *ret = NULL;
    if (pThis->prevMsgSegment != NULL) {
        cstrFinalize(pThis->prevMsgSegment);
        ret = rsCStrGetSzStrNoNULL(pThis->prevMsgSegment);
    }
    return ret;
}


int ATTR_NONNULL() strmGetPrevWasNL(const strm_t *const pThis) {
    return pThis->bPrevWasNL;
}


/* output (current) file name for debug log purposes. Falls back to various
 * levels of impreciseness if more precise name is not known.
 */
static const char *getFileDebugName(const strm_t *const pThis) {
    return (pThis->pszCurrFName == NULL) ? ((pThis->pszFName == NULL) ? "N/A" : (char *)pThis->pszFName)
                                         : (const char *)pThis->pszCurrFName;
}

/* Try to resolve a size limit situation. This is used to support custom-file size handlers
 * for omfile. It first runs the command, and then checks if we are still above the size
 * treshold. Note that this works only with single file names, NOT with circular names.
 * Note that pszCurrFName can NOT be taken from pThis, because the stream is closed when
 * we are called (and that destroys pszCurrFName, as there is NO CURRENT file name!). So
 * we need to receive the name as a parameter.
 * initially wirtten 2005-06-21, moved to this class & updates 2009-06-01, both rgerhards
 */
static rsRetVal resolveFileSizeLimit(strm_t *pThis, uchar *pszCurrFName) {
    uchar *pParams;
    uchar *pCmd;
    uchar *p;
    off_t actualFileSize;
    rsRetVal localRet;
    DEFiRet;
    ISOBJ_TYPE_assert(pThis, strm);
    assert(pszCurrFName != NULL);

    if (pThis->pszSizeLimitCmd == NULL) {
        ABORT_FINALIZE(RS_RET_NON_SIZELIMITCMD); /* nothing we can do in this case... */
    }

    /* we first check if we have command line parameters. We assume this,
     * when we have a space in the program name. If we find it, everything after
     * the space is treated as a single argument.
     */
    CHKmalloc(pCmd = ustrdup(pThis->pszSizeLimitCmd));

    for (p = pCmd; *p && *p != ' '; ++p) {
        /* JUST SKIP */
    }

    if (*p == ' ') {
        *p = '\0'; /* pretend string-end */
        pParams = p + 1;
    } else
        pParams = NULL;

    /* the execProg() below is probably not great, but at least is is
     * fairly secure now. Once we change the way file size limits are
     * handled, we should also revisit how this command is run (and
     * with which parameters).   rgerhards, 2007-07-20
     */
    execProg(pCmd, 1, pParams, pThis->bSizeLimitCmdPassFileName ? pszCurrFName : NULL);

    free(pCmd);

    localRet = getFileSize(pszCurrFName, &actualFileSize);

    if (localRet == RS_RET_OK && actualFileSize >= pThis->iSizeLimit) {
        ABORT_FINALIZE(RS_RET_SIZELIMITCMD_DIDNT_RESOLVE); /* OK, it didn't work out... */
    } else if (localRet != RS_RET_FILE_NOT_FOUND) {
        /* file not found is OK, the command may have moved away the file */
        ABORT_FINALIZE(localRet);
    }

finalize_it:
    if (iRet != RS_RET_OK) {
        if (iRet == RS_RET_SIZELIMITCMD_DIDNT_RESOLVE) {
            LogError(0, RS_RET_ERR,
                     "file size limit cmd for file '%s' "
                     "did no resolve situation\n",
                     pszCurrFName);
        } else {
            LogError(0, RS_RET_ERR,
                     "file size limit cmd for file '%s' "
                     "failed with code %d.\n",
                     pszCurrFName, iRet);
        }
        pThis->bDisabled = 1;
    }

    RETiRet;
}


/* Check if the file has grown beyond the configured omfile iSizeLimit
 * and, if so, initiate processing.
 */
static rsRetVal doSizeLimitProcessing(strm_t *pThis) {
    uchar *pszCurrFName = NULL;
    DEFiRet;

    ISOBJ_TYPE_assert(pThis, strm);
    assert(pThis->iSizeLimit != 0);
    assert(pThis->fd != -1);

    if (pThis->iCurrOffs >= pThis->iSizeLimit) {
        /* strmCloseFile() destroys the current file name, so we
         * need to preserve it.
         */
        CHKmalloc(pszCurrFName = ustrdup(pThis->pszCurrFName));
        /* Rotation continues to use this stream, so only the file is
         * closed. The async writer (if any) and the caller's lock on
         * pThis->mut stay as they are; see strmCloseFile() for the full
         * close that also ends the writer.
         */
        strmDrainWrites(pThis);
        CHKiRet(strmReleaseFile(pThis));
        CHKiRet(resolveFileSizeLimit(pThis, pszCurrFName));
    }

finalize_it:
    free(pszCurrFName);
    RETiRet;
}


/* now, we define type-specific handlers. The provide a generic functionality,
 * but for this specific type of strm. The mapping to these handlers happens during
 * strm construction. Later on, handlers are called by pointers present in the
 * strm instance object.
 */

/* Open the current file. With bTrustedLinks, a symbolic link anywhere in the
 * path is followed only if it belongs to root, see openTrustedLinks(). With
 * bLinksByOwner, the rule of openLinksByOwner() applies. */
static int openCurrFile(const strm_t *const pThis, const int flags) {
    const char *const name = (const char *)pThis->pszCurrFName;
    if (pThis->bLinksByOwner) {
        linkInfo_t info;
        struct stat sb;
        const int fd = openLinksByOwner(name, flags, &info);
        if (fd != -1 && pThis->bOwnerRequired && (fstat(fd, &sb) != 0 || sb.st_uid != pThis->ownerRequired)) {
            /* The name was found via a link of ownerRequired, and now stands for a file of somebody else. */
            close(fd);
            errno = EPERM;
            return -1;
        }
        return fd;
    }
    return pThis->bTrustedLinks ? openTrustedLinks(name, flags, pThis->tOpenMode) : open(name, flags, pThis->tOpenMode);
}

/**
 * @brief Open the underlying file descriptor and initialize stream state.
 *
 * This performs the actual open(2), detects TTYs, and initializes the crypto
 * provider if configured. In async mode, a mutex protects the open/init sequence
 * from concurrent close/reopen operations.
 */
static rsRetVal doPhysOpen(strm_t *pThis) {
    int iFlags = 0;
    struct stat statOpen;
    const sbool bDoLock = (pThis->bAsyncWrite != 0);
    sbool bNeedOpenErrLog = 0;
    int openErrno = 0;
    rsRetVal openErrcode = RS_RET_OK;
    DEFiRet;
    ISOBJ_TYPE_assert(pThis, strm);

    /* compute which flags we need to provide to open */
    switch (pThis->tOperationsMode) {
        case STREAMMODE_READ:
            iFlags = O_CLOEXEC | O_NOCTTY | O_RDONLY;
            break;
        case STREAMMODE_WRITE: /* legacy mode used inside queue engine */
            iFlags = O_CLOEXEC | O_NOCTTY | O_WRONLY | O_CREAT;
            break;
        case STREAMMODE_WRITE_TRUNC:
            iFlags = O_CLOEXEC | O_NOCTTY | O_WRONLY | O_CREAT | O_TRUNC;
            break;
        case STREAMMODE_WRITE_APPEND:
            iFlags = O_CLOEXEC | O_NOCTTY | O_WRONLY | O_CREAT | O_APPEND;
            break;
        case STREAMMMODE_INVALID:
        default:
            assert(0);
            break;
    }
    if (pThis->sType == STREAMTYPE_NAMED_PIPE) {
        DBGPRINTF("Note: stream '%s' is a named pipe, open with O_NONBLOCK\n", pThis->pszCurrFName);
        iFlags |= O_NONBLOCK;
    }
#ifdef O_NOFOLLOW
    if (pThis->bNoFollowFinal) {
        iFlags |= O_NOFOLLOW;
    }
#endif

    /* Preparation verifies the resulting descriptor, including replacement races. */
    if (pThis->localOutput) iFlags |= O_NONBLOCK;

    /* Keep lock held through open + init to avoid async close/open races. */
    if (bDoLock) d_pthread_mutex_lock(&pThis->mut);
    pThis->fd = openCurrFile(pThis, iFlags | O_LARGEFILE);

    const int errno_save = errno; /* dbgprintf can mangle it! */
    DBGPRINTF("file '%s' opened as #%d with mode %d\n", pThis->pszCurrFName, pThis->fd, (int)pThis->tOpenMode);
    if (pThis->fd < 0) {
        pThis->fd = -1; /* the only value that means "not open" elsewhere */
        const rsRetVal errcode = (errno_save == ENOENT) ? RS_RET_FILE_NOT_FOUND : RS_RET_FILE_OPEN_ERROR;
        if (pThis->fileNotFoundError) {
            if (pThis->noRepeatedErrorOutput == 0) {
                /* Defer LogError until after mutex unlock to avoid lock-order inversion
                 * with internal message logging paths.
                 */
                bNeedOpenErrLog = 1;
                openErrno = errno_save;
                openErrcode = errcode;
                pThis->noRepeatedErrorOutput = 1;
            }
        } else {
            DBGPRINTF("file '%s': open error", pThis->pszCurrFName);
        }
        ABORT_FINALIZE(errcode);
    } else {
        pThis->noRepeatedErrorOutput = 0;
    }

    if (pThis->tOperationsMode == STREAMMODE_READ) {
        if (fstat(pThis->fd, &statOpen) == -1) {
            DBGPRINTF("Error: cannot obtain inode# for file %s\n", pThis->pszCurrFName);
            ABORT_FINALIZE(RS_RET_IO_ERROR);
        }
        pThis->inode = statOpen.st_ino;
    }

    if (!ustrcmp(pThis->pszCurrFName, UCHAR_CONSTANT(_PATH_CONSOLE)) || isatty(pThis->fd)) {
        DBGPRINTF("file %d is a tty-type file\n", pThis->fd);
        pThis->bIsTTY = 1;
    } else {
        pThis->bIsTTY = 0;
    }

    if (pThis->cryprov != NULL) {
        CHKiRet(pThis->cryprov->OnFileOpen(pThis->cryprovData, pThis->pszCurrFName, &pThis->cryprovFileData,
                                           (pThis->tOperationsMode == STREAMMODE_READ) ? 'r' : 'w'));
        pThis->cryprov->SetDeleteOnClose(pThis->cryprovFileData, pThis->bDeleteOnClose);
    }

finalize_it:
    if (bDoLock) d_pthread_mutex_unlock(&pThis->mut);
    if (bNeedOpenErrLog) {
        LogError(openErrno, openErrcode, "file '%s': open error", pThis->pszCurrFName);
    }
    RETiRet;
}


static rsRetVal strmSetCurrFName(strm_t *pThis) {
    DEFiRet;

    if (pThis->sType == STREAMTYPE_FILE_CIRCULAR) {
        CHKiRet(genFileName(&pThis->pszCurrFName, pThis->pszDir, pThis->lenDir, pThis->pszFName, pThis->lenFName,
                            pThis->iCurrFNum, pThis->iFileNumDigits));
    } else {
        if (pThis->pszDir == NULL) {
            if ((pThis->pszCurrFName = ustrdup(pThis->pszFName)) == NULL) ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
        } else {
            CHKiRet(genFileName(&pThis->pszCurrFName, pThis->pszDir, pThis->lenDir, pThis->pszFName, pThis->lenFName,
                                -1, 0));
        }
    }
finalize_it:
    RETiRet;
}

/* This function checks if the actual file has changed and, if so, resets the
 * offset. This is support for monitoring files. It should be called after
 * deserializing the strm object and before doing any other operation on it
 * (most importantly not an open or seek!).
 */
static rsRetVal CheckFileChange(strm_t *pThis) {
    struct stat statName;
    DEFiRet;

    CHKiRet(strmSetCurrFName(pThis));
    if (stat((char *)pThis->pszCurrFName, &statName) == -1) ABORT_FINALIZE(RS_RET_IO_ERROR);
    DBGPRINTF(
        "CheckFileChange: stream/after deserialize checking for file change "
        "on '%s', inode %u/%u, size/currOffs %llu/%llu\n",
        pThis->pszCurrFName, (unsigned)pThis->inode, (unsigned)statName.st_ino, (long long unsigned)statName.st_size,
        (long long unsigned)pThis->iCurrOffs);
    if (pThis->inode != statName.st_ino || statName.st_size < pThis->iCurrOffs) {
        DBGPRINTF("stream: file %s has changed\n", pThis->pszCurrFName);
        pThis->iCurrOffs = 0;
    }
finalize_it:
    RETiRet;
}


/* open a strm file
 * It is OK to call this function when the stream is already open. In that
 * case, it returns immediately with RS_RET_OK
 */
static rsRetVal strmOpenFile(strm_t *pThis) {
    DEFiRet;
    off_t offset;

    assert(pThis != NULL);

    if (pThis->fd != -1) ABORT_FINALIZE(RS_RET_OK);

    free(pThis->pszCurrFName);
    pThis->pszCurrFName = NULL; /* used to prevent mem leak in case of error */

    if (pThis->pszFName == NULL) ABORT_FINALIZE(RS_RET_FILE_PREFIX_MISSING);

    CHKiRet(strmSetCurrFName(pThis));

    CHKiRet(doPhysOpen(pThis));

    pThis->iCurrOffs = 0;
    pThis->iBufPtrMax = 0;
    CHKiRet(getFileSize(pThis->pszCurrFName, &offset));
    if (pThis->tOperationsMode == STREAMMODE_WRITE_APPEND) {
        pThis->iCurrOffs = offset;
    } else if (pThis->tOperationsMode == STREAMMODE_WRITE_TRUNC) {
        if (offset != 0) {
            LogError(0, 0,
                     "file '%s' opened for truncate write, but "
                     "already contains %zd bytes\n",
                     pThis->pszCurrFName, (ssize_t)offset);
        }
    }

    DBGOPRINT((obj_t *)pThis, "opened file '%s' for %s as %d\n", pThis->pszCurrFName,
              (pThis->tOperationsMode == STREAMMODE_READ) ? "READ" : "WRITE", pThis->fd);

finalize_it:
    if (iRet == RS_RET_OK) {
        assert(pThis->fd != -1);
    } else {
        if (pThis->pszCurrFName != NULL) {
            free(pThis->pszCurrFName);
            pThis->pszCurrFName = NULL; /* just to prevent mis-adressing down the road... */
        }
        if (pThis->fd != -1) {
            close(pThis->fd);
            pThis->fd = -1;
        }
    }
    RETiRet;
}


/* Only called before worker startup or by the main-thread HUP owner while the
 * instance mutex is held. O_NONBLOCK prevents accidentally waiting on a FIFO;
 * fstat qualifies the actual open descriptor instead of a racy pathname check. */
rsRetVal strmPrepareLocalOutput(strm_t *const pThis) {
    struct stat st;
    DEFiRet;
    assert(!pThis->bAsyncWrite && !pThis->iZipLevel && !pThis->bSync && !pThis->cryprov);
    assert(pThis->sType == STREAMTYPE_FILE_SINGLE && pThis->iSizeLimit == 0);
    pThis->localOutput = 1;
    CHKiRet(strmOpenFile(pThis));
    if (fstat(pThis->fd, &st) != 0 || !S_ISREG(st.st_mode)) ABORT_FINALIZE(RS_RET_IO_ERROR);
finalize_it:
    RETiRet;
}

/* Cancellation cannot establish how much of a write reached the destination.
 * Forget pending bytes without flushing or closing. The queue retains the
 * unresolved source lease; a retry can duplicate external bytes. iCurrOffs is
 * not authoritative after cancellation and this plain append mode never uses
 * it for positioning, rotation or delivery accounting. */
void strmDiscardLocalOutput(strm_t *const pThis) {
    assert(pThis->localOutput && !pThis->bAsyncWrite && !pThis->iZipLevel && !pThis->cryprov);
    pThis->iBufPtr = 0;
}

/* wait for the output writer thread to be done. This must be called before actions
 * that require data to be persisted. May be called in non-async mode and is a null
 * operation than. Must be called with the mutex locked.
 */
static void strmWaitAsyncWriterDone(strm_t *pThis) {
    if (pThis->bAsyncWrite) {
        /* awake writer thread and make it write out everything */
        while (pThis->iCnt > 0) {
            pthread_cond_signal(&pThis->notEmpty);
            d_pthread_cond_wait(&pThis->isEmpty, &pThis->mut);
        }
    }
}

/* stop the writer thread (we MUST be runnnig asynchronously when this method
 * is called!). Note that the mutex must be locked! -- rgerhards, 2009-07-06
 */
static void stopWriter(strm_t *const pThis) {
    pThis->bStopWriter = 1;
    pthread_cond_signal(&pThis->notEmpty);
    d_pthread_mutex_unlock(&pThis->mut);
    pthread_join(pThis->writerThreadID, NULL);
}


/* close a strm file
 * Note that the bDeleteOnClose flag is honored. If it is set, the file will be
 * deleted after close. This is in support for the qRead thread.
 * Note: it is valid to call this function when the physical file is closed. If so,
 * strmCloseFile() will still check if there is any unwritten data inside buffers
 * (this may be the case) and, if so, will open the file, write the data, and then
 * close it again (this is done via strmFlushInternal and friends).
 */
static rsRetVal strmCloseFile(strm_t *pThis) {
    strmDrainWrites(pThis);
    if (pThis->tOperationsMode != STREAMMODE_READ && pThis->bAsyncWrite) {
        /* ends the writer thread; note that this unlocks pThis->mut */
        stopWriter(pThis);
    }
    return strmReleaseFile(pThis);
}


/* Write out all data still buffered for a write stream, including the
 * compression trailer, so that it is in the file before the file is closed.
 * With async writes, returns only after the writer thread has written all
 * pending buffers; the thread itself keeps running. Must be called with
 * pThis->mut locked if async writes are used. Does nothing for read streams.
 */
static void strmDrainWrites(strm_t *pThis) {
    if (pThis->tOperationsMode == STREAMMODE_READ) return;
    strmWaitAsyncWriterDone(pThis); /* buffers queued before the flush */
    strmFlushInternal(pThis, 0);
    /* The flush may have queued the last input to the compressor. */
    strmWaitAsyncWriterDone(pThis);
    if (pThis->iZipLevel) {
        doZipFinish(pThis);
    }
    strmWaitAsyncWriterDone(pThis); /* buffers queued by zip finish */
}


/* Close the file of a stream and reset the per-file state. Buffered data
 * must already have been written (see strmDrainWrites()). Honors
 * bDeleteOnClose. Leaves the async writer, if any, untouched.
 */
static rsRetVal strmReleaseFile(strm_t *pThis) {
    off64_t currOffs;
    DEFiRet;

    assert(pThis != NULL);
    DBGOPRINT((obj_t *)pThis, "file %d(%s) closing, bDeleteOnClose %d\n", pThis->fd, getFileDebugName(pThis),
              pThis->bDeleteOnClose);

    /* if we have a signature provider, we must make sure that the crypto
     * state files are opened and proper close processing happens. */
    if (pThis->cryprov != NULL && pThis->fd == -1) {
        const rsRetVal localRet = strmOpenFile(pThis);
        if (localRet != RS_RET_OK) {
            LogError(0, localRet,
                     "could not open file %s, this "
                     "may result in problems with encryption - "
                     "unfortunately, we cannot do anything against "
                     "this.",
                     pThis->pszCurrFName);
        }
    }

    /* the file may already be closed (or never have opened), so guard
     * against this. -- rgerhards, 2010-03-19
     */
    if (pThis->fd != -1) {
        DBGOPRINT((obj_t *)pThis, "file %d(%s) closing\n", pThis->fd, getFileDebugName(pThis));
        currOffs = lseek64(pThis->fd, 0, SEEK_CUR);
        close(pThis->fd);
        pThis->fd = -1;
        pThis->inode = 0;
        if (pThis->cryprov != NULL) {
            pThis->cryprov->OnFileClose(pThis->cryprovFileData, currOffs);
            pThis->cryprovFileData = NULL;
        }
    }

    if (pThis->fdDir != -1) {
        /* close associated directory handle, if it is open */
        close(pThis->fdDir);
        pThis->fdDir = -1;
    }

    if (pThis->bDeleteOnClose) {
        if (pThis->pszCurrFName == NULL) {
            CHKiRet(genFileName(&pThis->pszCurrFName, pThis->pszDir, pThis->lenDir, pThis->pszFName, pThis->lenFName,
                                pThis->iCurrFNum, pThis->iFileNumDigits));
        }
        DBGPRINTF("strmCloseFile: deleting '%s'\n", pThis->pszCurrFName);
        if (unlink((char *)pThis->pszCurrFName) == -1) {
            char errStr[1024];
            int err = errno;
            rs_strerror_r(err, errStr, sizeof(errStr));
            DBGPRINTF("error %d unlinking '%s' - ignored: %s\n", errno, pThis->pszCurrFName, errStr);
        }
    }

    pThis->iCurrOffs = 0; /* we are back at begin of file */

finalize_it:
    free(pThis->pszCurrFName);
    pThis->pszCurrFName = NULL;
    RETiRet;
}


/* switch to next strm file
 * This method must only be called if we are in a multi-file mode!
 */
static rsRetVal strmNextFile(strm_t *pThis) {
    DEFiRet;

    assert(pThis != NULL);
    assert(pThis->sType == STREAMTYPE_FILE_CIRCULAR);
    assert(pThis->fd != -1);

    if (pThis->iMaxFiles <= 0) {
        LogError(0, RS_RET_CONF_PARAM_INVLD, "stream: circular file mode requires iMaxFiles > 0, but is %d",
                 pThis->iMaxFiles);
        ABORT_FINALIZE(RS_RET_CONF_PARAM_INVLD);
    }

    CHKiRet(strmCloseFile(pThis));

    /* we do modulo operation to ensure we obey the iMaxFile property. This will always
     * result in a file number lower than iMaxFile, so it if wraps, the name is back to
     * 0, which results in the first file being overwritten. Not desired for queues, so
     * make sure their iMaxFiles is large enough. But it is well-desired for other
     * use cases, e.g. a circular output log file. -- rgerhards, 2008-01-10
     */
    pThis->iCurrFNum = (pThis->iCurrFNum + 1) % pThis->iMaxFiles;

finalize_it:
    RETiRet;
}


/* handle the EOF case of a stream
 * The EOF case is somewhat complicated, as the proper action depends on the
 * mode the stream is in. If there are multiple files (circular logs, most
 * important use case is queue files!), we need to close the current file and
 * try to open the next one.
 * rgerhards, 2008-02-13
 */
static rsRetVal ATTR_NONNULL() strmHandleEOF(strm_t *const pThis) {
    DEFiRet;

    ISOBJ_TYPE_assert(pThis, strm);
    switch (pThis->sType) {
        case STREAMTYPE_FILE_SINGLE:
        case STREAMTYPE_NAMED_PIPE:
            ABORT_FINALIZE(RS_RET_EOF);
            break;
        case STREAMTYPE_FILE_CIRCULAR:
            /* we have multiple files and need to switch to the next one */
            /* TODO: think about emulating EOF in this case (not yet needed) */
            DBGOPRINT((obj_t *)pThis, "file %d EOF\n", pThis->fd);
            CHKiRet(strmNextFile(pThis));
            break;
        case STREAMTYPE_FILE_MONITOR:
            DBGOPRINT((obj_t *)pThis, "file '%s' (%d) EOF, rotationCheck %d\n", pThis->pszCurrFName, pThis->fd,
                      pThis->rotationCheck);
            DBGPRINTF("RGER: EOF!\n");
            ABORT_FINALIZE(RS_RET_EOF);
            break;
        default:
            // No action needed for other cases
            break;
    }

finalize_it:
    RETiRet;
}


/* helper to checkTruncation */
static rsRetVal ATTR_NONNULL()
    rereadTruncated(strm_t *const pThis, const int err_no, const char *const reason, const long long data) {
    DEFiRet;

    LogMsg(err_no, RS_RET_FILE_TRUNCATED, LOG_WARNING,
           "file '%s': truncation detected, "
           "(%s) - re-start reading from beginning (data %lld)",
           pThis->pszCurrFName, reason, data);
    DBGPRINTF("checkTruncation, file %s last buffer CHANGED\n", pThis->pszCurrFName);
    CHKiRet(strmCloseFile(pThis));
    CHKiRet(strmOpenFile(pThis));
    iRet = RS_RET_FILE_TRUNCATED;

finalize_it:
    RETiRet;
}
/* Tell if the open file is now shorter than the current read offset, which
 * means it was truncated. If the size cannot be determined, this is reported
 * and treated as "not truncated", so reading simply goes on.
 */
static int ATTR_NONNULL() fileShorterThanOffset(strm_t *const pThis, off64_t *const pSize) {
    struct stat st;
    if (fstat(pThis->fd, &st) != 0) {
        LogError(errno, RS_RET_IO_ERROR, "file '%s': cannot fstat() for truncation check, ignored",
                 pThis->pszCurrFName);
        return 0;
    }
    *pSize = (off64_t)st.st_size;
    return *pSize < (off64_t)pThis->iCurrOffs;
}


/* helper to read:
 * Check if file has been truncated since last read and, if so, re-set reading
 * to begin of file. To detect truncation, we try to re-read the last block.
 * If that does not succeed or different data than from the original read is
 * returned, truncation is assumed.
 * Only to be used if truncation detection is enabled, and only right
 * before the next read.
 * If nothing was read into the buffer yet (fresh open, or an offset taken
 * over from the state file), there is no block to compare. Then the only
 * reliable sign of truncation is a file that is now shorter than our read
 * position; see fileShorterThanOffset().
 * rgerhards, 2018-09-20
 */
static rsRetVal ATTR_NONNULL() checkTruncation(strm_t *const pThis) {
    DEFiRet;
    off64_t ret;
    assert(pThis->bReopenOnTruncate);
    assert(pThis->fd != -1);

    DBGPRINTF("checkTruncation, file %s, iBufPtrMax %zd\n", pThis->pszCurrFName, pThis->iBufPtrMax);
    if (pThis->iBufPtrMax == 0) {
        off64_t fileSize;
        if (fileShorterThanOffset(pThis, &fileSize)) {
            iRet = rereadTruncated(pThis, 0, "file size smaller than current offset", (long long)fileSize);
        }
        FINALIZE;
    }

    const off64_t backseek = -1 * (off64_t)pThis->iBufPtrMax;
    ret = lseek64(pThis->fd, backseek, SEEK_CUR);
    if (ret < 0) {
        iRet = rereadTruncated(pThis, errno, "cannot seek backward to begin of last block", backseek);
        FINALIZE;
    }

    const ssize_t lenRead = read(pThis->fd, pThis->pIOBuf_truncation, pThis->iBufPtrMax);
    if (lenRead != (ssize_t)pThis->iBufPtrMax) {
        iRet = rereadTruncated(pThis, errno, "last block could not be re-read", lenRead);
        FINALIZE;
    }

    if (!memcmp(pThis->pIOBuf_truncation, pThis->pIOBuf, pThis->iBufPtrMax)) {
        DBGPRINTF("checkTruncation, file %s last buffer unchanged\n", pThis->pszCurrFName);
    } else {
        iRet = rereadTruncated(pThis, errno, "last block data different", 0);
    }

finalize_it:
    RETiRet;
}


/* read the next buffer from disk
 * rgerhards, 2008-02-13
 */
static rsRetVal strmReadBuf(strm_t *pThis, int *padBytes) {
    DEFiRet;
    int bRun;
    long iLenRead;
    size_t actualDataLen;
    size_t toRead;
    ssize_t bytesLeft;

    ISOBJ_TYPE_assert(pThis, strm);
    /* We need to try read at least twice because we may run into EOF and need to switch files. */
    bRun = 1;
    while (bRun) {
        /* first check if we need to (re)open the file. We may have switched to a new one in
         * circular mode or it may have been rewritten (rotated) if we monitor a file
         * rgerhards, 2008-02-13
         */
        CHKiRet(strmOpenFile(pThis));
        if (pThis->cryprov == NULL) {
            toRead = pThis->sIOBufSize;
        } else {
            CHKiRet(pThis->cryprov->GetBytesLeftInBlock(pThis->cryprovFileData, &bytesLeft));
            if (bytesLeft == -1 || bytesLeft > (ssize_t)pThis->sIOBufSize) {
                toRead = pThis->sIOBufSize;
            } else {
                toRead = (size_t)bytesLeft;
            }
        }
        if (pThis->bReopenOnTruncate) {
            rsRetVal localRet = checkTruncation(pThis);
            if (localRet == RS_RET_FILE_TRUNCATED) {
                continue;
            }
            CHKiRet(localRet);
        }
        iLenRead = read(pThis->fd, pThis->pIOBuf, toRead);
        DBGOPRINT((obj_t *)pThis, "file %d read %ld bytes\n", pThis->fd, iLenRead);
        /* pIOBuf is not NUL-terminated: print with a precision, never past
         * the bytes just read (iLenRead may also be -1 here) */
        DBGOPRINT((obj_t *)pThis, "file %d read %.*s\n", pThis->fd, iLenRead > 0 ? (int)iLenRead : 0,
                  (char *)pThis->pIOBuf);
        /* end crypto */
        if (iLenRead == 0) {
            CHKiRet(strmHandleEOF(pThis));
        } else if (iLenRead < 0)
            ABORT_FINALIZE(RS_RET_IO_ERROR);
        else { /* good read */
            /* here we place our crypto interface */
            if (pThis->cryprov != NULL) {
                actualDataLen = iLenRead;
                pThis->cryprov->Decrypt(pThis->cryprovFileData, pThis->pIOBuf, &actualDataLen);
                *padBytes = iLenRead - actualDataLen;
                iLenRead = actualDataLen;
                DBGOPRINT((obj_t *)pThis,
                          "encrypted file %d pad bytes %d, actual "
                          "data %ld\n",
                          pThis->fd, *padBytes, iLenRead);
            } else {
                *padBytes = 0;
            }
            pThis->iBufPtrMax = iLenRead;
            bRun = 0; /* exit loop */
        }
    }
    /* if we reach this point, we had a good read */
    pThis->iBufPtr = 0;

finalize_it:
    RETiRet;
}


/* debug output of current buffer */
void strmDebugOutBuf(const strm_t *const pThis) {
    int strtIdx = pThis->iBufPtr - 50;
    if (strtIdx < 0) strtIdx = 0;
    DBGOPRINT((obj_t *)pThis, "strmRead ungetc %d, index %zd, max %zd, buf '%.*s', CURR: '%.*s'\n", pThis->iUngetC,
              pThis->iBufPtr, pThis->iBufPtrMax, (int)pThis->iBufPtrMax - strtIdx, pThis->pIOBuf + strtIdx,
              (int)(pThis->iBufPtrMax - pThis->iBufPtr), pThis->pIOBuf + pThis->iBufPtr);
}

/* logically "read" a character from a file. What actually happens is that
 * data is taken from the buffer. Only if the buffer is full, data is read
 * directly from file. In that case, a read is performed blockwise.
 * rgerhards, 2008-01-07
 * NOTE: needs to be enhanced to support sticking with a strm entry (if not
 * deleted).
 */
static rsRetVal strmReadChar(strm_t *pThis, uchar *pC) {
    int padBytes = 0; /* in crypto mode, we may have some padding (non-data) bytes */
    DEFiRet;

    assert(pThis != NULL);
    assert(pC != NULL);

    /* DEV debug only: DBGOPRINT((obj_t*) pThis, "strmRead index %zd, max %zd\n", pThis->iBufPtr,
    pThis->iBufPtrMax); */
    if (pThis->iUngetC != -1) { /* do we have an "unread" char that we need to provide? */
        *pC = pThis->iUngetC;
        ++pThis->iCurrOffs; /* one more octet read */
        pThis->iUngetC = -1;
        ABORT_FINALIZE(RS_RET_OK);
    }

    /* do we need to obtain a new buffer? */
    if (pThis->iBufPtr >= pThis->iBufPtrMax) {
        CHKiRet(strmReadBuf(pThis, &padBytes));
    }
    pThis->iCurrOffs += padBytes;

    /* if we reach this point, we have data available in the buffer */

    *pC = pThis->pIOBuf[pThis->iBufPtr++];
    ++pThis->iCurrOffs; /* one more octet read */

finalize_it:
    RETiRet;
}


/* unget a single character just like ungetc(). As with that call, there is only a single
 * character buffering capability.
 * rgerhards, 2008-01-07
 */
static rsRetVal strmUnreadChar(strm_t *pThis, uchar c) {
    assert(pThis != NULL);
    assert(pThis->iUngetC == -1);
    pThis->iUngetC = c;
    --pThis->iCurrOffs; /* one less octet read - NOTE: this can cause problems if we got a file change
    and immediately do an unread and the file is on a buffer boundary and the stream is then persisted.
    With the queue, this can not happen as an Unread is only done on record begin, which is never split
    accross files. For other cases we accept the very remote risk. -- rgerhards, 2008-01-12 */

    return RS_RET_OK;
}

/* Move a partial line that an earlier read left behind (it hit EOF before
 * the terminating LF) to the front of pDst. Does nothing if there is none.
 */
static rsRetVal ATTR_NONNULL() strmTakeLineSegment(strm_t *const pThis, cstr_t *const pDst) {
    DEFiRet;
    if (pThis->prevLineSegment == NULL) FINALIZE;
    cstrFinalize(pThis->prevLineSegment);
    DBGPRINTF("stream: continuing partial line '%s'\n", rsCStrGetSzStrNoNULL(pThis->prevLineSegment));
    CHKiRet(cstrAppendCStr(pDst, pThis->prevLineSegment));
    cstrDestruct(&pThis->prevLineSegment);
finalize_it:
    RETiRet;
}


/* Apply trimLineOverBytes: a record longer than the limit is cut to the
 * limit, and a LF is added to mark the cut (historic behaviour that existing
 * setups may rely on).
 */
static rsRetVal ATTR_NONNULL() readLineApplyLimit(cstr_t *const pStr, const uint32_t limit) {
    DEFiRet;
    const size_t have = cstrLen(pStr);
    if (limit == 0 || have <= limit) FINALIZE;
    DBGPRINTF("stream: record of %zu bytes cut to %u bytes\n", have, limit);
    CHKiRet(rsCStrTruncate(pStr, have - limit));
    CHKiRet(cstrAppendChar(pStr, '\n'));
finalize_it:
    RETiRet;
}


/* Text that stands for a LF inside a multi-line record. If LF escaping is
 * requested, this is the configured replacement or "#012" if none was
 * configured; otherwise it is the LF itself.
 */
typedef struct readLineSep_s {
    const uchar *txt;
    size_t len;
} readLineSep_t;

static void ATTR_NONNULL(1)
    readLineSepInit(readLineSep_t *const pSep, const sbool bEscapeLF, const uchar *const escapeLFString) {
    if (!bEscapeLF) {
        pSep->txt = (const uchar *)"\n";
    } else if (escapeLFString == NULL) {
        pSep->txt = (const uchar *)"#012";
    } else {
        pSep->txt = escapeLFString;
    }
    pSep->len = ustrlen(pSep->txt);
}


/* Remove the separator that was appended for the last LF of a record. The
 * record can only be shorter than the separator if the state came from a
 * state file written with another escapeLF.replacement; then all of it goes.
 */
static rsRetVal ATTR_NONNULL() readLineDropSep(cstr_t *const pStr, const size_t sepLen) {
    const size_t have = cstrLen(pStr);
    const size_t drop = (have < sepLen) ? have : sepLen;
    return (drop > 0) ? rsCStrTruncate(pStr, drop) : RS_RET_OK;
}


/* readMode 1: a record ends at an empty line. The LFs inside the record are
 * replaced by the separator; the separator added for the LF right before the
 * empty line is removed again. An empty line that is not preceded by record
 * text yields an empty record, which the caller skips.
 * pThis->bPrevWasNL tells if the last character taken was a LF. It is part
 * of the persisted stream state, so a record can continue after a restart.
 */
static rsRetVal ATTR_NONNULL()
    readLineParagraph(strm_t *const pThis, cstr_t *const pStr, uchar c, const readLineSep_t *const pSep) {
    DEFiRet;
    for (;;) {
        if (c == '\n') {
            if (cstrLen(pStr) == 0) break; /* empty record */
            if (pThis->bPrevWasNL) {
                /* second LF in a row: the record is complete */
                CHKiRet(readLineDropSep(pStr, pSep->len));
                break;
            }
            CHKiRet(rsCStrAppendStrWithLen(pStr, pSep->txt, pSep->len));
            pThis->bPrevWasNL = 1;
        } else {
            CHKiRet(cstrAppendChar(pStr, c));
            pThis->bPrevWasNL = 0;
        }
        CHKiRet(strmReadChar(pThis, &c));
    }
    pThis->bPrevWasNL = 0;
finalize_it:
    RETiRet;
}


/* readMode 2: a record starts with a line that does not begin with a space
 * or TAB; following lines that do begin with one belong to it. A LF inside
 * the record becomes the configured replacement, including an empty
 * replacement. With escaping disabled the record retains its final LF.
 */
static rsRetVal ATTR_NONNULL() readLineIndented(
    strm_t *const pThis, cstr_t *const pStr, uchar c, const readLineSep_t *const pSep, const sbool bEscapeLF) {
    DEFiRet;
    for (;;) {
        if (cstrLen(pStr) == 0) {
            if (c == '\n') break; /* empty record */
            CHKiRet(cstrAppendChar(pStr, c));
        } else if (pThis->bPrevWasNL) {
            const int isContinuation = (c == ' ' || c == '\t');
            if (!isContinuation) {
                /* c already belongs to the next record */
                CHKiRet(strmUnreadChar(pThis, c));
                if (bEscapeLF) CHKiRet(readLineDropSep(pStr, pSep->len));
                break;
            }
            CHKiRet(cstrAppendChar(pStr, c));
            pThis->bPrevWasNL = 0;
        } else if (c == '\n') {
            if (bEscapeLF) {
                CHKiRet(rsCStrAppendStrWithLen(pStr, pSep->txt, pSep->len));
            } else {
                CHKiRet(cstrAppendChar(pStr, '\n'));
            }
            pThis->bPrevWasNL = 1;
        } else {
            CHKiRet(cstrAppendChar(pStr, c));
        }
        CHKiRet(strmReadChar(pThis, &c));
    }
    pThis->bPrevWasNL = 0;
finalize_it:
    RETiRet;
}


/* Read one record from a stream file into a newly created string, which the
 * caller must destruct. The terminating LF is consumed but not returned.
 *
 * mode selects how records are delimited (imfile readMode):
 * 0 - one line is one record
 * 1 - records are separated by an empty line
 * 2 - lines that start with a space or TAB continue the previous record
 *
 * bEscapeLF and escapeLFString select how a LF inside a record is
 * represented (modes 1 and 2 only). trimLineOverBytes cuts long records
 * (modes 0 and 2 only). If strtOffs is not NULL, it receives the offset at
 * which the record started.
 *
 * If the read ends early (normally at EOF), the text read so far is kept in
 * pThis->prevLineSegment and becomes the start of the next record.
 */
static rsRetVal ATTR_NONNULL(1, 2) strmReadLine(strm_t *const pThis,
                                                cstr_t **ppCStr,
                                                uint8_t mode,
                                                sbool bEscapeLF,
                                                const uchar *const escapeLFString,
                                                uint32_t trimLineOverBytes,
                                                int64 *const strtOffs) {
    uchar c;
    readLineSep_t sep;
    DEFiRet;

    assert(pThis != NULL);
    assert(ppCStr != NULL);

    readLineSepInit(&sep, bEscapeLF, escapeLFString);
    CHKiRet(cstrConstruct(ppCStr));
    CHKiRet(strmReadChar(pThis, &c));
    CHKiRet(strmTakeLineSegment(pThis, *ppCStr));

    switch (mode) {
        case 0:
            while (c != '\n') {
                CHKiRet(cstrAppendChar(*ppCStr, c));
                CHKiRet(strmReadChar(pThis, &c));
            }
            CHKiRet(readLineApplyLimit(*ppCStr, trimLineOverBytes));
            break;
        case 1:
            CHKiRet(readLineParagraph(pThis, *ppCStr, c, &sep));
            break;
        case 2:
            CHKiRet(readLineIndented(pThis, *ppCStr, c, &sep, bEscapeLF));
            CHKiRet(readLineApplyLimit(*ppCStr, trimLineOverBytes));
            break;
        default:
            /* imfile only passes 0..2; keep the record empty otherwise */
            break;
    }
    cstrFinalize(*ppCStr);

finalize_it:
    if (iRet == RS_RET_OK) {
        if (strtOffs != NULL) {
            *strtOffs = pThis->strtOffs;
        }
        pThis->strtOffs = pThis->iCurrOffs; /* the next record starts here */
    } else if (*ppCStr != NULL) {
        /* keep what we have; the next call continues with it. If the copy
         * cannot be made, the partial text is lost, but the stream stays
         * consistent. */
        if (cstrLen(*ppCStr) > 0 && rsCStrConstructFromCStr(&pThis->prevLineSegment, *ppCStr) != RS_RET_OK) {
            pThis->prevLineSegment = NULL;
        }
        cstrDestruct(ppCStr);
    }

    RETiRet;
}

/* check if the current multi line read is timed out
 * @return 0 - no timeout, something else - timeout
 */
int strmReadMultiLine_isTimedOut(const strm_t *const __restrict__ pThis) {
    /* note: order of evaluation is choosen so that the most inexpensive
     * processing flow is used.
     */
    DBGPRINTF(
        "strmReadMultiline_isTimedOut: prevMsgSeg %p, readTimeout %d, "
        "lastRead %lld\n",
        pThis->prevMsgSegment, pThis->readTimeout, (long long)pThis->lastRead);
    return ((pThis->readTimeout) && (pThis->prevMsgSegment != NULL) &&
            (getTime(NULL) > pThis->lastRead + pThis->readTimeout));
}


/* Read one physical line (without its LF) into a new string. c is the first
 * character, already read. If EOF comes before the LF, the text is kept as
 * pThis->prevLineSegment so that the next call continues the line, and the
 * EOF is returned.
 */
static rsRetVal ATTR_NONNULL() multiLineReadPhysLine(strm_t *const pThis, uchar c, cstr_t **const ppLine) {
    DEFiRet;
    CHKiRet(cstrConstruct(ppLine));
    CHKiRet(strmTakeLineSegment(pThis, *ppLine));
    while (c != '\n') {
        CHKiRet(cstrAppendChar(*ppLine, c));
        const rsRetVal rRead = strmReadChar(pThis, &c);
        if (rRead != RS_RET_OK) {
            if (rRead == RS_RET_EOF) {
                CHKiRet(rsCStrConstructFromCStr(&pThis->prevLineSegment, *ppLine));
            }
            ABORT_FINALIZE(rRead);
        }
    }
    cstrFinalize(*ppLine);
finalize_it:
    RETiRet;
}


/* Hand the message assembled so far to the caller. Returns 1 if there was
 * one to hand over. While the rest of an oversized message is discarded,
 * nothing is handed over.
 */
static int ATTR_NONNULL() multiLineEmit(strm_t *const pThis, cstr_t **const ppCStr) {
    if (pThis->ignoringMsg || pThis->prevMsgSegment == NULL) return 0;
    *ppCStr = pThis->prevMsgSegment;
    pThis->prevMsgSegment = NULL;
    pThis->bPrevMsgSegComplete = 0;
    return 1;
}


/* Add a continuation line to the message being assembled. A message may
 * grow up to maxMsgSize bytes. If the line does not fit, the part that fits
 * is added, the message is handed to the caller (*pbDone is set), and the
 * rest of the line starts the next message - or, with discardTruncatedMsg,
 * the rest of this message is skipped.
 */
static rsRetVal ATTR_NONNULL(1, 2, 3, 4) multiLineAppend(strm_t *const pThis,
                                                         cstr_t *const pLine,
                                                         cstr_t **const ppCStr,
                                                         int *const pbDone,
                                                         const sbool bEscapeLF,
                                                         const uchar *const escapeLFString,
                                                         const sbool discardTruncatedMsg,
                                                         const sbool msgDiscardingError) {
    const size_t maxMsgSize = glblGetMaxLine(runConf);
    DEFiRet;

    if (pThis->prevMsgSegment == NULL) {
        /* first line we see: initial poll or after a timeout */
        CHKiRet(rsCStrConstructFromCStr(&pThis->prevMsgSegment, pLine));
        FINALIZE;
    }

    if (!bEscapeLF) {
        CHKiRet(cstrAppendChar(pThis->prevMsgSegment, '\n'));
    } else if (escapeLFString == NULL) {
        CHKiRet(rsCStrAppendStrWithLen(pThis->prevMsgSegment, (const uchar *)"\\n", 2));
    } else {
        CHKiRet(rsCStrAppendStr(pThis->prevMsgSegment, escapeLFString));
    }

    const size_t lineLen = cstrLen(pLine);
    if (lineLen == 0) FINALIZE;

    const size_t msgLen = cstrLen(pThis->prevMsgSegment);
    if (msgLen + lineLen < maxMsgSize) {
        CHKiRet(cstrAppendCStr(pThis->prevMsgSegment, pLine));
        FINALIZE;
    }

    /* too large: take what fits, then split */
    const size_t fits = (msgLen < maxMsgSize) ? maxMsgSize - msgLen : 0;
    if (fits > 0) {
        CHKiRet(rsCStrAppendStrWithLen(pThis->prevMsgSegment, rsCStrGetBufBeg(pLine), fits));
    }
    *ppCStr = pThis->prevMsgSegment;
    *pbDone = 1;
    pThis->prevMsgSegment = NULL;
    if (fits < lineLen) {
        /* the rest of the line; if the line fit exactly, nothing is left */
        CHKiRet(rsCStrConstructFromszStr(&pThis->prevMsgSegment, rsCStrGetBufBeg(pLine) + fits));
    }
    if (discardTruncatedMsg) {
        pThis->ignoringMsg = 1;
    }
    if (msgDiscardingError) {
        LogError(0, RS_RET_ERR, "imfile error: message received is larger than max msg size; %s",
                 discardTruncatedMsg ? "rest of message will not be processed"
                                     : "message will be split and processed as another message");
    }

finalize_it:
    RETiRet;
}


/* Read a multi-line message from a stream file. Message boundaries come
 * from a POSIX ERE that the caller compiled in advance (compiling per call
 * would be far too slow). imfile permits only one of the two regexes.
 * With start_preg, a matching line begins a new message, so the message
 * assembled so far is complete. With end_preg, a matching line is the last
 * one of the current message.
 * added 2015-05-12 rgerhards
 */
rsRetVal ATTR_NONNULL(1, 2) strmReadMultiLine(strm_t *pThis,
                                              cstr_t **ppCStr,
                                              regex_t *start_preg,
                                              regex_t *end_preg,
                                              const sbool bEscapeLF,
                                              const uchar *const escapeLFString,
                                              const sbool discardTruncatedMsg,
                                              const sbool msgDiscardingError,
                                              int64 *const strtOffs) {
    uchar c;
    int bDone = 0;
    cstr_t *thisLine = NULL;
    const time_t tCurr = pThis->readTimeout ? getTime(NULL) : 0;
    DEFiRet;

    if (pThis->bPrevMsgSegComplete) {
        /* the tail of an oversized line that also ended its message */
        bDone = multiLineEmit(pThis, ppCStr);
        pThis->bPrevMsgSegComplete = 0;
    }

    while (!bDone) {
        CHKiRet(strmReadChar(pThis, &c)); /* immediately exit on EOF */
        pThis->lastRead = tCurr;
        CHKiRet(multiLineReadPhysLine(pThis, c, &thisLine));
        const char *const szLine = (const char *)rsCStrGetSzStrNoNULL(thisLine);

        if (start_preg != NULL && regexec(start_preg, szLine, 0, NULL, 0) == 0) {
            /* the previous message (if any) is complete; this line starts the next one */
            bDone = multiLineEmit(pThis, ppCStr);
            if (pThis->prevMsgSegment != NULL) {
                /* not handed over because it is being discarded */
                cstrDestruct(&pThis->prevMsgSegment);
            }
            CHKiRet(rsCStrConstructFromCStr(&pThis->prevMsgSegment, thisLine));
            pThis->ignoringMsg = 0;
        } else {
            if (!pThis->ignoringMsg) {
                CHKiRet(multiLineAppend(pThis, thisLine, ppCStr, &bDone, bEscapeLF, escapeLFString, discardTruncatedMsg,
                                        msgDiscardingError));
            }
            if (end_preg != NULL && regexec(end_preg, szLine, 0, NULL, 0) == 0) {
                /* this line completes the current message */
                if (pThis->ignoringMsg) {
                    /* the kept tail belongs to the discarded message */
                    if (pThis->prevMsgSegment != NULL) cstrDestruct(&pThis->prevMsgSegment);
                    pThis->ignoringMsg = 0;
                } else if (bDone) {
                    /* the line was split: its tail is a message of its own,
                     * handed out by the next call */
                    pThis->bPrevMsgSegComplete = 1;
                } else {
                    bDone = multiLineEmit(pThis, ppCStr);
                }
            }
        }
        cstrDestruct(&thisLine);
    }

finalize_it:
    *strtOffs = pThis->strtOffs;
    if (thisLine != NULL) {
        cstrDestruct(&thisLine);
    }
    if (iRet == RS_RET_OK) {
        pThis->strtOffs = pThis->iCurrOffs; /* we are at begin of next line */
        cstrFinalize(*ppCStr);
    } else {
        if (pThis->readTimeout && (pThis->prevMsgSegment != NULL) && (tCurr > pThis->lastRead + pThis->readTimeout)) {
            if (rsCStrConstructFromCStr(ppCStr, pThis->prevMsgSegment) == RS_RET_OK) {
                cstrFinalize(*ppCStr);
                cstrDestruct(&pThis->prevMsgSegment);
                pThis->bPrevMsgSegComplete = 0;
                pThis->lastRead = tCurr;
                pThis->strtOffs = pThis->iCurrOffs; /* we are at begin of next line */
                dbgprintf("stream: generated msg based on timeout: %s\n", cstrGetSzStrNoNULL(*ppCStr));
                iRet = RS_RET_OK;
            }
        }
    }
    RETiRet;
}

/* Standard-Constructor for the strm object
 */
BEGINobjConstruct(strm) /* be sure to specify the object type also in END macro! */
    pThis->iCurrFNum = 1;
    pThis->fd = -1;
    pThis->fdDir = -1;
    pThis->iUngetC = -1;
    pThis->bVeryReliableZip = 0;
    pThis->sType = STREAMTYPE_FILE_SINGLE;
    pThis->sIOBufSize = glblGetIOBufSize();
    pThis->tOpenMode = 0600;
    pThis->compressionDriver = STRM_COMPRESS_ZIP;
    pThis->pszSizeLimitCmd = NULL;
    pThis->bSizeLimitCmdPassFileName = 1;
    pThis->prevLineSegment = NULL;
    pThis->prevMsgSegment = NULL;
    pThis->strtOffs = 0;
    pThis->ignoringMsg = 0;
    pThis->bPrevWasNL = 0;
    pThis->fileNotFoundError = 1;
    pThis->noRepeatedErrorOutput = 0;
    pThis->lastRead = getTime(NULL);
ENDobjConstruct(strm)


/* ConstructionFinalizer
 * rgerhards, 2008-01-09
 */
static rsRetVal strmConstructFinalize(strm_t *pThis) {
    pthread_mutexattr_t mutAttr;
    rsRetVal localRet;
    int i;
    DEFiRet;

    assert(pThis != NULL);

    const size_t padding = pThis->cryprov == NULL ? 0 : CRYPROV_MAX_PADDING;
    if (pThis->sIOBufSize > SIZE_MAX - padding - 128) ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
    const size_t capacity = pThis->sIOBufSize + padding;

    pThis->iBufPtrMax = 0; /* results in immediate read request */
    if (pThis->iZipLevel) { /* do we need a zip buf? */
        if (pThis->compressionDriver == STRM_COMPRESS_ZSTD) {
            localRet = objUse(zstdw, LM_ZSTDW_FILENAME);
            if (localRet != RS_RET_OK) {
                pThis->iZipLevel = 0;
                LogError(0, localRet,
                         "stream was requested with zstd compression mode, "
                         "but zstdw module unavailable - using without compression\n");
            }
        } else {
            assert(pThis->compressionDriver == STRM_COMPRESS_ZIP);
            localRet = objUse(zlibw, LM_ZLIBW_FILENAME);
            if (localRet != RS_RET_OK) {
                pThis->iZipLevel = 0;
                LogError(0, localRet,
                         "stream was requested with zip mode, but zlibw "
                         "module unavailable - using without zip\n");
            }
        }
        /* we use the same size as the original buf, as we would like
         * to make sure we can write out everything with a SINGLE api call!
         * We add another 128 bytes to take care of the gzip header and "all eventualities".
         */
        CHKmalloc(pThis->pZipBuf = (Bytef *)malloc(capacity + 128));
    }

    /* if we are set to sync, we must obtain a file handle to the directory for fsync() purposes */
    if (pThis->bSync && !pThis->bIsTTY && pThis->pszDir != NULL) {
        pThis->fdDir = open((char *)pThis->pszDir, O_RDONLY | O_CLOEXEC | O_NOCTTY);
        if (pThis->fdDir == -1) {
            char errStr[1024];
            int err = errno;
            rs_strerror_r(err, errStr, sizeof(errStr));
            DBGPRINTF(
                "error %d opening directory file for fsync() use - fsync for directory "
                "disabled: %s\n",
                errno, errStr);
        }
    }

    /* if we have a flush interval, we need to do async writes in any case */
    if (pThis->iFlushInterval != 0) {
        pThis->bAsyncWrite = 1;
    }

    DBGPRINTF("file stream %s params: flush interval %d, async write %d\n", getFileDebugName(pThis),
              pThis->iFlushInterval, pThis->bAsyncWrite);

    /* if we work asynchronously, we need a couple of synchronization objects */
    if (pThis->bAsyncWrite) {
        /* the mutex must be recursive, because objects may call into other
         * object identifiers recursively.
         */
        pthread_mutexattr_init(&mutAttr);
        pthread_mutexattr_settype(&mutAttr, PTHREAD_MUTEX_RECURSIVE);
        pthread_mutex_init(&pThis->mut, &mutAttr);
        pthread_cond_init(&pThis->notFull, 0);
        pthread_cond_init(&pThis->notEmpty, 0);
        pthread_cond_init(&pThis->isEmpty, 0);
        pThis->iCnt = pThis->iEnq = pThis->iDeq = 0;
        for (i = 0; i < STREAM_ASYNC_NUMBUFS; ++i) {
            CHKmalloc(pThis->asyncBuf[i].pBuf = (uchar *)malloc(capacity));
        }
        pThis->pIOBuf = pThis->asyncBuf[0].pBuf;
        pThis->bStopWriter = 0;
        if (pthread_create(&pThis->writerThreadID, &default_thread_attr, asyncWriterThread, pThis) != 0)
            DBGPRINTF("ERROR: stream %p cold not create writer thread\n", pThis);
    } else {
        /* we work synchronously, so we need to alloc a fixed pIOBuf */
        CHKmalloc(pThis->pIOBuf = (uchar *)malloc(capacity));
        CHKmalloc(pThis->pIOBuf_truncation = (char *)malloc(pThis->sIOBufSize));
    }

finalize_it:
    RETiRet;
}


/* destructor for the strm object */
BEGINobjDestruct(strm) /* be sure to specify the object type also in END and CODESTART macros! */
    int i;
    CODESTARTobjDestruct(strm);
    /* we need to stop the ZIP writer */
    if (pThis->bAsyncWrite) /* Note: mutex will be unlocked in strmCloseFile/stopWriter! */
        d_pthread_mutex_lock(&pThis->mut);

    /* strmClose() will handle read-only files as well as need to open
     * files that have unwritten buffers. -- rgerhards, 2010-03-09
     */
    strmCloseFile(pThis);

    if (pThis->bAsyncWrite) {
        pthread_mutex_destroy(&pThis->mut);
        pthread_cond_destroy(&pThis->notFull);
        pthread_cond_destroy(&pThis->notEmpty);
        pthread_cond_destroy(&pThis->isEmpty);
        for (i = 0; i < STREAM_ASYNC_NUMBUFS; ++i) {
            free(pThis->asyncBuf[i].pBuf);
        }
    } else {
        free(pThis->pIOBuf);
        free(pThis->pIOBuf_truncation);
    }

    /* Finally, we can free the resources.
     * IMPORTANT: we MUST free this only AFTER the ansyncWriter has been stopped, else
     * we get random errors...
     */
    if (pThis->compressionDriver == STRM_COMPRESS_ZSTD && pThis->zstd.cctx != NULL) {
        zstdw.Destruct(pThis);
    }
    if (pThis->prevLineSegment) cstrDestruct(&pThis->prevLineSegment);
    if (pThis->prevMsgSegment) cstrDestruct(&pThis->prevMsgSegment);
    free(pThis->pszDir);
    free(pThis->pZipBuf);
    free(pThis->pszCurrFName);
    free(pThis->pszFName);
    free(pThis->pszSizeLimitCmd);
    pThis->bStopWriter = 2; /* RG: use as flag for destruction */
ENDobjDestruct(strm)


/* check if we need to open a new file (in output mode only).
 * The decision is based on file size AND record delimition state.
 * This method may also be called on a closed file, in which case
 * it immediately returns.
 */
static rsRetVal strmCheckNextOutputFile(strm_t *pThis) {
    DEFiRet;

    if (pThis->fd == -1 || pThis->sType != STREAMTYPE_FILE_CIRCULAR) FINALIZE;

    /* wait for output to be empty, so that our counts are correct */
    strmWaitAsyncWriterDone(pThis);

    if (pThis->iCurrOffs >= pThis->iMaxFileSize) {
        DBGOPRINT((obj_t *)pThis, "max file size %ld reached for %d, now %ld - starting new file\n",
                  (long)pThis->iMaxFileSize, pThis->fd, (long)pThis->iCurrOffs);
        CHKiRet(strmNextFile(pThis));
    }

finalize_it:
    RETiRet;
}


/* Tell if a write error on a terminal means that it was hung up (for
 * example by vhangup()). Such a terminal works again once it is reopened.
 * Linux reports EIO here, most other systems EBADF. FreeBSD may also report
 * ENXIO or EIO (FreeBSD bugs 200429 and 211033).
 */
static int ttyWasHungUp(const int err) {
#if defined(__FreeBSD__)
    return err == EBADF || err == ENXIO || err == EIO;
#elif defined(linux)
    return err == EIO;
#else
    return err == EBADF;
#endif
}


/* close the current file descriptor (if still valid) and open the file again */
static rsRetVal ATTR_NONNULL() strmReopenFd(strm_t *const pThis, const int bFdValid) {
    if (bFdValid && pThis->fd != -1) {
        close(pThis->fd);
    }
    pThis->fd = -1;
    return doPhysOpen(pThis);
}


/* Decide what to do after write() failed with err. Returns RS_RET_OK if the
 * write should be retried (possibly on a reopened descriptor) and an error
 * if the data cannot be written.
 */
static rsRetVal ATTR_NONNULL() strmHandleWriteError(strm_t *const pThis, const int err) {
    DEFiRet;

    if (err == EINTR) FINALIZE; /* interrupted, simply retry */

    /* local queue output: the descriptor is owned by the main thread and
     * only replaced on HUP, so a worker must not reopen it */
    if (pThis->localOutput) ABORT_FINALIZE(RS_RET_IO_ERROR);

    if (err == EBADF) {
        DBGPRINTF(
            "file %s: errno %d, fd %d no longer valid, recovery by "
            "reopen; if you see this, consider reporting at "
            "https://github.com/rsyslog/rsyslog/issues/3404 "
            "so that we know when it happens. Include output of uname -a. "
            "OS error reason",
            pThis->pszCurrFName, err, pThis->fd);
        CHKiRet(strmReopenFd(pThis, 0));
        FINALIZE;
    }

    LogError(err, RS_RET_IO_ERROR,
             "file '%s'[%d] write error - see "
             "https://www.rsyslog.com/solving-rsyslog-write-errors/ for help "
             "OS error",
             pThis->pszCurrFName, pThis->fd);

    if (pThis->bIsTTY) {
        /* only a hang-up can be cured; anything else would make us retry forever */
        if (!ttyWasHungUp(err)) ABORT_FINALIZE(RS_RET_IO_ERROR);
        CHKiRet(strmReopenFd(pThis, 1));
    } else if (err == ENOTCONN || err == EIO) {
        /* e.g. a network file system that lost its server: a new descriptor may work */
        CHKiRet(strmReopenFd(pThis, 1));
    } else {
        ABORT_FINALIZE(RS_RET_IO_ERROR);
    }

finalize_it:
    RETiRet;
}


#ifdef __FreeBSD__
/* The FreeBSD console does not turn LF into CR LF by itself (FreeBSD bug
 * 199767), so for terminals we send a CR in front of every LF.
 * Writes the next piece of buf: either the CR for the LF at buf[0], or the
 * text up to the next LF that still needs its CR. *pbCrSent tells if the CR
 * for the LF at buf[0] was already sent. Returns like write(); the CR itself
 * is not counted, so 0 means "only the CR was written".
 */
static ssize_t ATTR_NONNULL()
    ttyWriteCRLF(const int fd, const char *const buf, const size_t len, sbool *const pbCrSent) {
    if (buf[0] == '\n' && !*pbCrSent) {
        const ssize_t r = write(fd, "\r", 1);
        if (r <= 0) return r;
        *pbCrSent = 1;
        return 0;
    }
    /* buf[0] is either not a LF or its CR is out; look for the next LF after it */
    const char *const nextLF = (len > 1) ? memchr(buf + 1, '\n', len - 1) : NULL;
    const size_t toWrite = (nextLF == NULL) ? len : (size_t)(nextLF - buf);
    const ssize_t r = write(fd, buf, toWrite);
    if (r > 0) *pbCrSent = 0;
    return r;
}
#endif


/* Write the whole buffer, calling write() as often as needed (partial
 * writes are legal). On return, *pLenBuf holds the number of bytes that
 * were actually written, also if an error ended the operation early.
 * rgerhards, 2009-06-08
 */
static rsRetVal ATTR_NONNULL(1, 2, 3) doWriteCall(strm_t *pThis, uchar *pBuf, size_t *pLenBuf) {
    size_t lenLeft = *pLenBuf;
    const char *pWrite = (const char *)pBuf;
    size_t totalWritten = 0;
    ssize_t iWritten = 0;
#ifdef __FreeBSD__
    sbool bCrSent = 0;
    const int bAddCR = pThis->bIsTTY && !pThis->iZipLevel && !pThis->cryprov;
#endif
    DEFiRet;
    ISOBJ_TYPE_assert(pThis, strm);

    while (lenLeft > 0) {
#ifdef __FreeBSD__
        if (bAddCR) {
            iWritten = ttyWriteCRLF(pThis->fd, pWrite, lenLeft, &bCrSent);
        } else
#endif
        {
            iWritten = write(pThis->fd, pWrite, lenLeft);
        }
        if (iWritten < 0) {
            const int err = errno;
            iWritten = 0; /* nothing written, the call below decides on a retry */
            CHKiRet(strmHandleWriteError(pThis, err));
#ifdef __FreeBSD__
            /* anything but EINTR means a new descriptor: a CR sent to the old one is lost */
            if (err != EINTR) bCrSent = 0;
#endif
            continue;
        }
        totalWritten += (size_t)iWritten;
        lenLeft -= (size_t)iWritten;
        pWrite += iWritten;
    }

    DBGOPRINT((obj_t *)pThis, "file %d write wrote %d bytes\n", pThis->fd, (int)iWritten);

finalize_it:
    *pLenBuf = totalWritten;
    RETiRet;
}


/* write memory buffer to a stream object.
 */
static rsRetVal doWriteInternal(strm_t *pThis, uchar *pBuf, const size_t lenBuf, const int bFlush) {
    DEFiRet;

    DBGOPRINT((obj_t *)pThis, "file %d(%s) doWriteInternal: bFlush %d\n", pThis->fd, getFileDebugName(pThis), bFlush);

    if (pThis->iZipLevel) {
        CHKiRet(doZipWrite(pThis, pBuf, lenBuf, bFlush));
    } else {
        /* write without zipping */
        CHKiRet(strmPhysWrite(pThis, pBuf, lenBuf));
    }

finalize_it:
    RETiRet;
}


/* This function is called to "do" an async write call, what primarily means that
 * the data is handed over to the writer thread (which will then do the actual write
 * in parallel). Note that the stream mutex has already been locked by the
 * strmWrite...() calls. Also note that we always have only a single producer,
 * so we can simply serially assign the next free buffer to it and be sure that
 * the very some producer comes back in sequence to submit the then-filled buffers.
 * This also enables us to timout on partially written buffers. -- rgerhards, 2009-07-06
 */
static rsRetVal doAsyncWriteInternal(strm_t *pThis, size_t lenBuf, const int bFlushZip) {
    DEFiRet;
    ISOBJ_TYPE_assert(pThis, strm);

    DBGOPRINT((obj_t *)pThis,
              "file %d(%s) doAsyncWriteInternal at begin: "
              "iCnt %d, iEnq %d, bFlushZip %d\n",
              pThis->fd, getFileDebugName(pThis), pThis->iCnt, pThis->iEnq, bFlushZip);
    /* the -1 below is important, because we need one buffer for the main thread! */
    while (pThis->iCnt >= STREAM_ASYNC_NUMBUFS - 1) d_pthread_cond_wait(&pThis->notFull, &pThis->mut);

    pThis->asyncBuf[pThis->iEnq % STREAM_ASYNC_NUMBUFS].lenBuf = lenBuf;
    pThis->pIOBuf = pThis->asyncBuf[++pThis->iEnq % STREAM_ASYNC_NUMBUFS].pBuf;
    if (!pThis->bFlushNow) /* if we already need to flush, do not overwrite */
        pThis->bFlushNow = bFlushZip;

    pThis->bDoTimedWait = 0; /* everything written, no need to timeout partial buffer writes */
    if (++pThis->iCnt == 1) {
        pthread_cond_signal(&pThis->notEmpty);
        DBGOPRINT((obj_t *)pThis, "doAsyncWriteInternal signaled notEmpty\n");
    }
    DBGOPRINT((obj_t *)pThis,
              "file %d(%s) doAsyncWriteInternal at exit: "
              "iCnt %d, iEnq %d, bFlushZip %d\n",
              pThis->fd, getFileDebugName(pThis), pThis->iCnt, pThis->iEnq, bFlushZip);

    RETiRet;
}


/* schedule writing to the stream. Depending on our concurrency settings,
 * this either directly writes to the stream or schedules writing via
 * the background thread. -- rgerhards, 2009-07-07
 */
static rsRetVal strmSchedWrite(strm_t *pThis, uchar *pBuf, size_t lenBuf, const int bFlushZip) {
    DEFiRet;

    assert(pThis != NULL);

    /* we need to reset the buffer pointer BEFORE calling the actual write
     * function. Otherwise, in circular mode, the write function will
     * potentially close the file, then close will flush and as the
     * buffer pointer is nonzero, will re-call into this code here. In
     * the end result, we than have a problem (and things are screwed
     * up). So we reset the buffer pointer first, and all this can
     * not happen. It is safe to do so, because that pointer is NOT
     * used inside the write functions. -- rgerhads, 2010-03-10
     */
    pThis->iBufPtr = 0; /* we are at the begin of a new buffer */
    if (pThis->bAsyncWrite) {
        CHKiRet(doAsyncWriteInternal(pThis, lenBuf, bFlushZip));
    } else {
        CHKiRet(doWriteInternal(pThis, pBuf, lenBuf, bFlushZip));
    }


finalize_it:
    RETiRet;
}


/* This is the writer thread for asynchronous mode.
 * -- rgerhards, 2009-07-06
 */
static void *asyncWriterThread(void *pPtr) {
    int iDeq;
    struct timespec t;
    sbool bTimedOut = 0;
    strm_t *pThis = (strm_t *)pPtr;
    int err;
    uchar thrdName[256] = "rs:";
    ISOBJ_TYPE_assert(pThis, strm);

    ustrncpy(thrdName + 3, pThis->pszFName, sizeof(thrdName) - 4);
    dbgOutputTID((char *)thrdName);
#if defined(HAVE_PRCTL) && defined(PR_SET_NAME)
    if (prctl(PR_SET_NAME, (char *)thrdName, 0, 0, 0) != 0) {
        DBGPRINTF("prctl failed, not setting thread name for '%s'\n", "stream writer");
    }
#endif

    d_pthread_mutex_lock(&pThis->mut);
    while (1) { /* loop broken inside */
        while (pThis->iCnt == 0) {
            DBGOPRINT((obj_t *)pThis,
                      "file %d(%s) asyncWriterThread new iteration, "
                      "iCnt %d, bTimedOut %d, iFlushInterval %d\n",
                      pThis->fd, getFileDebugName(pThis), pThis->iCnt, bTimedOut, pThis->iFlushInterval);
            if (pThis->bStopWriter) {
                pthread_cond_broadcast(&pThis->isEmpty);
                d_pthread_mutex_unlock(&pThis->mut);
                goto finalize_it; /* break main loop */
            }
            if (bTimedOut && pThis->iBufPtr > 0) {
                /* if we timed out, we need to flush pending data */
                strmFlushInternal(pThis, 1);
                bTimedOut = 0;
                continue;
            }
            bTimedOut = 0;
            if (pThis->bDoTimedWait) {
                timeoutComp(&t, pThis->iFlushInterval * 1000); /* 1000 *millisconds* */
                if ((err = pthread_cond_timedwait(&pThis->notEmpty, &pThis->mut, &t)) != 0) {
                    DBGOPRINT((obj_t *)pThis, "file %d(%s) asyncWriterThread timed out\n", pThis->fd,
                              getFileDebugName(pThis));
                    bTimedOut = 1; /* simulate in any case */
                    if (err != ETIMEDOUT) {
                        char errStr[1024];
                        rs_strerror_r(err, errStr, sizeof(errStr));
                        DBGPRINTF(
                            "stream async writer timeout with error (%d): %s - "
                            "ignoring\n",
                            err, errStr);
                    }
                }
            } else {
                d_pthread_cond_wait(&pThis->notEmpty, &pThis->mut);
            }
        }

        DBGOPRINT((obj_t *)pThis,
                  "file %d(%s) asyncWriterThread awoken, "
                  "iCnt %d, bTimedOut %d\n",
                  pThis->fd, getFileDebugName(pThis), pThis->iCnt, bTimedOut);
        bTimedOut = 0; /* we may have timed out, but there *is* work to do... */

        iDeq = pThis->iDeq++ % STREAM_ASYNC_NUMBUFS;
        const int bFlush = (pThis->bFlushNow || bTimedOut) ? 1 : 0;
        pThis->bFlushNow = 0;

        /* now we can do the actual write in parallel */
        d_pthread_mutex_unlock(&pThis->mut);
        doWriteInternal(pThis, pThis->asyncBuf[iDeq].pBuf, pThis->asyncBuf[iDeq].lenBuf, bFlush);
        // TODO: error check????? 2009-07-06
        d_pthread_mutex_lock(&pThis->mut);
        if (pThis->iSizeLimit != 0 && pThis->fd != -1 && pThis->iCurrOffs >= pThis->iSizeLimit)
            pThis->bSizeLimitReached = 1;

        --pThis->iCnt;
        if (pThis->iCnt < STREAM_ASYNC_NUMBUFS) {
            pthread_cond_signal(&pThis->notFull);
            if (pThis->iCnt == 0) pthread_cond_broadcast(&pThis->isEmpty);
        }
    }
    /* Not reached */

finalize_it:
    DBGOPRINT((obj_t *)pThis, "file %d(%s) asyncWriterThread terminated\n", pThis->fd, getFileDebugName(pThis));
    return NULL; /* to keep pthreads happy */
}


/* sync the file to disk, so that any unwritten data is persisted. This
 * also syncs the directory and thus makes sure that the file survives
 * fatal failure. Note that we do NOT return an error status if the
 * sync fails. Doing so would probably cause more trouble than it
 * is worth (read: data loss may occur where we otherwise might not
 * have it). -- rgerhards, 2009-06-08
 */
#undef SYNCCALL
#if defined(HAVE_FDATASYNC) && !defined(__APPLE__)
    #define SYNCCALL(x) fdatasync(x)
#else
    #define SYNCCALL(x) fsync(x)
#endif
static rsRetVal syncFile(strm_t *pThis) {
    int ret;
    DEFiRet;

    if (pThis->bIsTTY) FINALIZE; /* TTYs can not be synced */

    DBGPRINTF("syncing file %d\n", pThis->fd);
    ret = SYNCCALL(pThis->fd);
    if (ret != 0) {
        char errStr[1024];
        int err = errno;
        rs_strerror_r(err, errStr, sizeof(errStr));
        DBGPRINTF("sync failed for file %d with error (%d): %s - ignoring\n", pThis->fd, err, errStr);
    }

    if (pThis->fdDir != -1) {
        if (fsync(pThis->fdDir) != 0) DBGPRINTF("stream/syncFile: fsync returned error, ignoring\n");
    }

finalize_it:
    RETiRet;
}
#undef SYNCCALL

/* physically write to the output file. the provided data is ready for
 * writing (e.g. zipped if we are requested to do that).
 * Note that if the write() API fails, we do not reset any pointers, but return
 * an error code. That means we may redo work in the next iteration.
 * rgerhards, 2009-06-04
 */
static rsRetVal strmPhysWrite(strm_t *pThis, uchar *pBuf, size_t lenBuf) {
    size_t iWritten;
    DEFiRet;
    ISOBJ_TYPE_assert(pThis, strm);

    DBGPRINTF("strmPhysWrite, stream %p, len %u\n", pThis, (unsigned)lenBuf);
    if (pThis->fd == -1) {
        if (pThis->localOutput) ABORT_FINALIZE(RS_RET_IO_ERROR);
        CHKiRet(strmOpenFile(pThis));
    }

    /* here we place our crypto interface */
    if (pThis->cryprov != NULL) {
        pThis->cryprov->Encrypt(pThis->cryprovFileData, pBuf, &lenBuf);
    }
    /* end crypto */

    iWritten = lenBuf;
    iRet = doWriteCall(pThis, pBuf, &iWritten);

    /* a failed write may have written part of the buffer, the offset must follow it */
    pThis->iCurrOffs += iWritten;
    /* update user counter, if provided */
    if (pThis->pUsrWCntr != NULL) *pThis->pUsrWCntr += iWritten;
    CHKiRet(iRet);

    if (pThis->bSync) {
        CHKiRet(syncFile(pThis));
    }

    if (pThis->sType == STREAMTYPE_FILE_CIRCULAR) {
        CHKiRet(strmCheckNextOutputFile(pThis));
    }

finalize_it:
    RETiRet;
}


/* write the output buffer in zip mode
 * This means we compress it first and then do a physical write.
 * Note that we always do a full deflateInit ... deflate ... deflateEnd
 * sequence. While this is not optimal, we need to do it because we need
 * to ensure that the file is readable even when we are aborted. Doing the
 * full sequence brings us as far towards this goal as possible (and not
 * doing it would be a total failure). It may be worth considering to
 * add a config switch so that the user can decide the risk he is ready
 * to take, but so far this is not yet implemented (not even requested ;)).
 * rgerhards, 2009-06-04
 */
static rsRetVal doZipWrite(strm_t *pThis, uchar *pBuf, size_t lenBuf, const int bFlush) {
    if (pThis->compressionDriver == STRM_COMPRESS_ZSTD) {
        return zstdw.doStrmWrite(pThis, pBuf, lenBuf, bFlush, strmPhysWrite);
    } else {
        return zlibw.doStrmWrite(pThis, pBuf, lenBuf, bFlush, strmPhysWrite);
    }
}


/* finish zlib buffer, to be called before closing the ZIP file (if
 * running in stream mode).
 */
static rsRetVal doZipFinish(strm_t *pThis) {
    if (pThis->compressionDriver == STRM_COMPRESS_ZSTD) {
        return zstdw.doCompressFinish(pThis, strmPhysWrite);
    } else {
        return zlibw.doCompressFinish(pThis, strmPhysWrite);
    }
}

/* flush stream output buffer to persistent storage. This can be called at any time
 * and is automatically called when the output buffer is full.
 * rgerhards, 2008-01-10
 */
static rsRetVal strmFlushInternal(strm_t *pThis, int bFlushZip) {
    DEFiRet;

    assert(pThis != NULL);
    DBGOPRINT((obj_t *)pThis, "strmFlushinternal: file %d(%s) flush, buflen %ld%s\n", pThis->fd,
              getFileDebugName(pThis), (long)pThis->iBufPtr, (pThis->iBufPtr == 0) ? " (no need to flush)" : "");

    if (pThis->tOperationsMode != STREAMMODE_READ && pThis->iBufPtr > 0) {
        iRet = strmSchedWrite(pThis, pThis->pIOBuf, pThis->iBufPtr, bFlushZip);
    }

    RETiRet;
}


/* flush stream output buffer to persistent storage. This can be called at any time
 * and is automatically called when the output buffer is full. This function is for
 * use by EXTERNAL callers. Do NOT use it internally. It locks the async writer
 * mutex if ther is need to do so.
 * rgerhards, 2010-03-18
 */
static rsRetVal strmFlush(strm_t *pThis) {
    DEFiRet;

    assert(pThis != NULL);

    DBGOPRINT((obj_t *)pThis, "file %d strmFlush\n", pThis->fd);

    if (pThis->bAsyncWrite) d_pthread_mutex_lock(&pThis->mut);
    CHKiRet(strmFlushInternal(pThis, 1));

finalize_it:
    if (pThis->bAsyncWrite) d_pthread_mutex_unlock(&pThis->mut);

    RETiRet;
}


/* seek a stream to a specific location. Pending writes are flushed, read data
 * is invalidated.
 * rgerhards, 2008-01-12
 */
static rsRetVal ATTR_NONNULL() strmSeek(strm_t *pThis, const off64_t offs) {
    DEFiRet;

    ISOBJ_TYPE_assert(pThis, strm);

    if (pThis->fd == -1) {
        CHKiRet(strmOpenFile(pThis));
    } else {
        CHKiRet(strmFlushInternal(pThis, 0));
    }
    DBGOPRINT((obj_t *)pThis, "file %d seek, pos %llu\n", pThis->fd, (long long unsigned)offs);
    const off64_t i = lseek64(pThis->fd, offs, SEEK_SET);
    if (i != offs) {
        LogError(errno, RS_RET_IO_ERROR,
                 "file %s: unexpected error seeking to "
                 "offset %lld (ret %lld) - further malfunctions may happen",
                 pThis->pszCurrFName, (long long)i, (long long)offs);
        ABORT_FINALIZE(RS_RET_IO_ERROR);
    }
    pThis->strtOffs = pThis->iCurrOffs = offs; /* we are now at *this* offset */
    pThis->iBufPtr = 0; /* buffer invalidated */

finalize_it:
    RETiRet;
}

/* multi-file seek, seeks to file number & offset within file. This
 * is a support function for the queue, in circular mode. DO NOT USE
 * IT FOR OTHER NEEDS - it may not work as expected. It will
 * seek to the new position and delete interim files, as it skips them.
 * Note: this code can be removed when the queue gets a new disk store
 * handler (if and when it does ;)).
 * The output parameter bytesDel receives the number of bytes that have
 * been deleted (if a file is deleted) or 0 if nothing was deleted.
 * rgerhards, 2012-11-07
 */
rsRetVal strmMultiFileSeek(strm_t *pThis, unsigned int FNum, off64_t offs, off64_t *bytesDel) {
    struct stat statBuf;
    int skipped_files;
    off64_t deletedBytes;
    DEFiRet;
    ISOBJ_TYPE_assert(pThis, strm);

    if (FNum == 0 && offs == 0) { /* happens during queue init */
        *bytesDel = 0;
        FINALIZE;
    }

    skipped_files = FNum - pThis->iCurrFNum;
    *bytesDel = 0;

    while (skipped_files > 0) {
        CHKiRet(genFileName(&pThis->pszCurrFName, pThis->pszDir, pThis->lenDir, pThis->pszFName, pThis->lenFName,
                            pThis->iCurrFNum, pThis->iFileNumDigits));
        dbgprintf("rger: processing file %s\n", pThis->pszCurrFName);
        memset(&statBuf, 0, sizeof(statBuf));
        deletedBytes = 0;
        if (stat((char *)pThis->pszCurrFName, &statBuf) != 0) {
            LogError(errno, RS_RET_IO_ERROR,
                     "unexpected error doing a stat() "
                     "on file %s - further malfunctions may happen",
                     pThis->pszCurrFName);
            /* we do NOT error-terminate here as this could worsen the
             * situation. As such, we just keep running and try to delete
             * as many files as possible.
             */
        } else {
            deletedBytes = statBuf.st_size;
            *bytesDel += deletedBytes;
        }
        DBGPRINTF(
            "strmMultiFileSeek: detected new filenum, was %u, new %u, "
            "deleting '%s' (%lld bytes)\n",
            pThis->iCurrFNum, FNum, pThis->pszCurrFName, (long long)deletedBytes);
        unlink((char *)pThis->pszCurrFName);
        if (pThis->cryprov != NULL) pThis->cryprov->DeleteStateFiles(pThis->pszCurrFName);
        free(pThis->pszCurrFName);
        pThis->pszCurrFName = NULL;
        pThis->iCurrFNum++;
        --skipped_files;
    }
    DBGOPRINT((obj_t *)pThis, "strmMultiFileSeek: deleted %lld bytes in this run\n", (long long)*bytesDel);
    pThis->strtOffs = pThis->iCurrOffs = offs;

finalize_it:
    RETiRet;
}


/* Delete the file the stream is currently positioned on, together with the
 * state files of a crypto provider. The file must be closed.
 */
static rsRetVal strmDeleteCurrFile(strm_t *pThis) {
    uchar *pszFName = NULL;
    DEFiRet;

    CHKiRet(genFileName(&pszFName, pThis->pszDir, pThis->lenDir, pThis->pszFName, pThis->lenFName, pThis->iCurrFNum,
                        pThis->iFileNumDigits));
    DBGOPRINT((obj_t *)pThis, "strmDeleteCurrFile: deleting '%s'\n", pszFName);
    unlink((char *)pszFName);
    if (pThis->cryprov != NULL) pThis->cryprov->DeleteStateFiles(pszFName);

finalize_it:
    free(pszFName);
    RETiRet;
}


/* Take back a record that could not be written completely. FNum and offs are
 * the file number and offset the stream had when the record was begun. What
 * is still buffered is dropped and the file is cut back to offs, so that the
 * next record starts at a record boundary again. This is a support function
 * for the queue, in circular mode. DO NOT USE IT FOR OTHER NEEDS.
 * With a crypto provider the cipher has advanced over the record and cannot
 * be set back. Writing then continues in a new file, which gets a cipher
 * state of its own; the file that was cut back ends at the record boundary.
 */
rsRetVal strmRollbackRecord(strm_t *pThis, const unsigned int FNum, const off64_t offs) {
    int crossed = 0;
    DEFiRet;
    ISOBJ_TYPE_assert(pThis, strm);

    pThis->iBufPtr = 0;
    pThis->bInRecord = 0;
    if (pThis->cryprov == NULL && pThis->iCurrFNum == FNum && pThis->iCurrOffs == offs) {
        FINALIZE; /* nothing reached the file */
    }

    if (pThis->iCurrFNum != FNum) {
        /* The record crossed a file boundary. The files after FNum hold
         * nothing but its continuation, so they go away as a whole.
         */
        crossed = 1;
        if (pThis->fd != -1) {
            CHKiRet(strmCloseFile(pThis));
        }
        while (pThis->iCurrFNum != FNum) {
            CHKiRet(strmDeleteCurrFile(pThis));
            /* undo the modulo step of strmNextFile() */
            pThis->iCurrFNum = (pThis->iCurrFNum == 0) ? pThis->iMaxFiles - 1 : pThis->iCurrFNum - 1;
        }
    }

    if (pThis->cryprov != NULL && offs == 0) {
        /* the record is all there is in this file, so the file is begun anew */
        if (pThis->fd != -1) {
            CHKiRet(strmCloseFile(pThis));
        }
        CHKiRet(strmDeleteCurrFile(pThis));
        FINALIZE;
    }

    if (pThis->fd == -1) {
        CHKiRet(strmOpenFile(pThis));
    }
    if (ftruncate(pThis->fd, offs) != 0) {
        LogError(errno, RS_RET_IO_ERROR, "file '%s': cannot truncate at offset %lld to remove a partial record",
                 pThis->pszCurrFName, (long long)offs);
        ABORT_FINALIZE(RS_RET_IO_ERROR);
    }
    CHKiRet(strmSeek(pThis, offs));
    if (pThis->cryprov != NULL) {
        CHKiRet(strmNextFile(pThis));
    }

finalize_it:
    if (iRet != RS_RET_OK) {
        /* A failed rollback must never leave the writer inside data that is
         * already committed: STREAMMODE_WRITE does not append, and a reopened
         * file starts at offset 0. Continue after what the file holds, or,
         * without a usable descriptor after a file switch, in the following
         * (deleted, so empty) file. The partial record then stays in the
         * file, as before this rollback existed, and the reader skips it. */
        if (pThis->fd != -1) {
            const off64_t end = lseek64(pThis->fd, 0, SEEK_END);
            if (end >= 0) pThis->iCurrOffs = end;
        } else if (crossed) {
            pThis->iCurrFNum = (FNum + 1) % pThis->iMaxFiles;
            pThis->iCurrOffs = 0;
        }
    }
    RETiRet;
}


/* seek to current offset. This is primarily a helper to readjust the OS file
 * pointer after a strm object has been deserialized.
 */
static rsRetVal strmSeekCurrOffs(strm_t *pThis) {
    off64_t targetOffs;
    uchar c;
    DEFiRet;

    ISOBJ_TYPE_assert(pThis, strm);

    if (pThis->cryprov == NULL || pThis->tOperationsMode != STREAMMODE_READ) {
        iRet = strmSeek(pThis, pThis->iCurrOffs);
        FINALIZE;
    }

    /* As the cryprov may use CBC or similiar things, we need to read skip data */
    targetOffs = pThis->iCurrOffs;
    pThis->strtOffs = pThis->iCurrOffs = 0;
    DBGOPRINT((obj_t *)pThis, "encrypted, doing skip read of %lld bytes\n", (long long)targetOffs);
    while (targetOffs != pThis->iCurrOffs) {
        CHKiRet(strmReadChar(pThis, &c));
    }
finalize_it:
    RETiRet;
}


/* write a *single* character to a stream object -- rgerhards, 2008-01-10
 */
static rsRetVal strmWriteChar(strm_t *__restrict__ const pThis, const uchar c) {
    DEFiRet;

    assert(pThis != NULL);

    if (pThis->bAsyncWrite) d_pthread_mutex_lock(&pThis->mut);

    if (pThis->bDisabled) ABORT_FINALIZE(RS_RET_STREAM_DISABLED);

    /* if the buffer is full, we need to flush before we can write */
    if (pThis->iBufPtr == pThis->sIOBufSize) {
        CHKiRet(strmFlushInternal(pThis, 0));
    }

    /* we now always have space for one character, so we simply copy it */
    *(pThis->pIOBuf + pThis->iBufPtr) = c;
    pThis->iBufPtr++;

finalize_it:
    if (pThis->bAsyncWrite) d_pthread_mutex_unlock(&pThis->mut);

    RETiRet;
}


/* write an integer value (actually a long) to a stream object
 * Note that we do not need to lock the mutex here, because we call
 * strmWrite(), which does the lock (aka: we must not lock it, else we
 * would run into a recursive lock, resulting in a deadlock!)
 */
static rsRetVal strmWriteLong(strm_t *__restrict__ const pThis, const long i) {
    DEFiRet;
    uchar szBuf[32];

    assert(pThis != NULL);

    CHKiRet(srUtilItoA((char *)szBuf, sizeof(szBuf), (number_t)i));
    CHKiRet(strmWrite(pThis, szBuf, strlen((char *)szBuf)));

finalize_it:
    RETiRet;
}


/* write memory buffer to a stream object.
 * process the data in chunks and copy it over to our buffer. The caller-provided data
 * may theoritically be larger than our buffer. In that case, we do multiple copies. One
 * may argue if it were more efficient to write out the caller-provided buffer in that case
 * and earlier versions of rsyslog did this. However, this introduces a lot of complexity
 * inside the buffered writer and potential performance bottlenecks when trying to solve
 * it. Now keep in mind that we actually do (almost?) never have a case where the
 * caller-provided buffer is larger than our one. So instead of optimizing a case
 * which normally does not exist, we expect some degradation in its case but make us
 * perform better in the regular cases. -- rgerhards, 2009-07-07
 * Note: the pThis->iBufPtr == pThis->sIOBufSize logic below looks a bit like an
 * on-off error. In fact, it is not, because iBufPtr always points to the next
 * *free* byte in the buffer. So if it is sIOBufSize - 1, there actually is one
 * free byte left. This came up during a code walkthrough and was considered
 * worth nothing. -- rgerhards, 2010-03-10
 */
static rsRetVal ATTR_NONNULL(1, 2)
    strmWrite(strm_t *__restrict__ const pThis, const uchar *__restrict__ const pBuf, size_t lenBuf) {
    DEFiRet;
    size_t iWrite;
    size_t iOffset;

    assert(pThis != NULL);
    assert(pBuf != NULL);

    if (pThis->bDisabled) ABORT_FINALIZE(RS_RET_STREAM_DISABLED);

    if (pThis->bAsyncWrite) d_pthread_mutex_lock(&pThis->mut);

    iOffset = 0;
    do {
        if (pThis->iBufPtr == pThis->sIOBufSize) {
            CHKiRet(strmFlushInternal(pThis, 0)); /* get a new buffer for rest of data */
        }
        iWrite = pThis->sIOBufSize - pThis->iBufPtr; /* this fits in current buf */
        if (iWrite > lenBuf) iWrite = lenBuf;
        memcpy(pThis->pIOBuf + pThis->iBufPtr, pBuf + iOffset, iWrite);
        pThis->iBufPtr += iWrite;
        iOffset += iWrite;
        lenBuf -= iWrite;
    } while (lenBuf > 0);

    /* now check if the buffer right at the end of the write is full and, if so,
     * write it. This seems more natural than waiting (hours?) for the next message...
     */
    if (pThis->iBufPtr == pThis->sIOBufSize) {
        CHKiRet(strmFlushInternal(pThis, 0)); /* get a new buffer for rest of data */
    }
    if (pThis->iSizeLimit != 0) {
        if (pThis->bAsyncWrite) {
            /* fd and iCurrOffs belong to the writer thread while it writes;
             * it flags the limit under mut, and we drain it before rotating.
             */
            if (pThis->bSizeLimitReached) {
                pThis->bSizeLimitReached = 0;
                strmWaitAsyncWriterDone(pThis);
                if (pThis->fd != -1) CHKiRet(doSizeLimitProcessing(pThis));
            }
        } else if (pThis->fd != -1) { /* Only check if fd already set */
            CHKiRet(doSizeLimitProcessing(pThis));
        }
    }


finalize_it:
    if (pThis->bAsyncWrite) {
        if (pThis->bDoTimedWait == 0) {
            /* we potentially have a partial buffer, so re-activate the
             * writer thread that it can set and pick up timeouts.
             */
            pThis->bDoTimedWait = 1;
            pthread_cond_signal(&pThis->notEmpty);
        }
        d_pthread_mutex_unlock(&pThis->mut);
    }

    RETiRet;
}


/* property set methods */
/* simple ones first */
DEFpropSetMeth(strm, iMaxFileSize, int64) DEFpropSetMeth(strm, iFileNumDigits, int)
    DEFpropSetMeth(strm, tOperationsMode, int) DEFpropSetMeth(strm, tOpenMode, mode_t)
        DEFpropSetMeth(strm, bNoFollowFinal, int) DEFpropSetMeth(strm, bTrustedLinks, int)
            DEFpropSetMeth(strm, compressionDriver, strm_compressionDriver_t) DEFpropSetMeth(strm, sType, strmType_t)
                DEFpropSetMeth(strm, iZipLevel, int) DEFpropSetMeth(strm, bVeryReliableZip, int)
                    DEFpropSetMeth(strm, bSync, int) DEFpropSetMeth(strm, bReopenOnTruncate, int)
                        DEFpropSetMeth(strm, sIOBufSize, size_t) DEFpropSetMeth(strm, iSizeLimit, off_t)
                            DEFpropSetMeth(strm, iFlushInterval, int) DEFpropSetMeth(strm, pszSizeLimitCmd, uchar *)
                                DEFpropSetMeth(strm, bSizeLimitCmdPassFileName, int)
                                    DEFpropSetMeth(strm, cryprov, cryprov_if_t *)
                                        DEFpropSetMeth(strm, cryprovData, void *)

    /* sets timeout in seconds */
    void ATTR_NONNULL() strmSetReadTimeout(strm_t *const __restrict__ pThis, const int val) {
    ISOBJ_TYPE_assert(pThis, strm);
    pThis->readTimeout = val;
}

static rsRetVal ATTR_NONNULL() strmSetbDeleteOnClose(strm_t *const pThis, const int val) {
    ISOBJ_TYPE_assert(pThis, strm);
    pThis->bDeleteOnClose = val;
    if (pThis->cryprov != NULL) {
        pThis->cryprov->SetDeleteOnClose(pThis->cryprovFileData, pThis->bDeleteOnClose);
    }
    return RS_RET_OK;
}

static rsRetVal ATTR_NONNULL() strmSetiMaxFiles(strm_t *const pThis, const int iNewVal) {
    ISOBJ_TYPE_assert(pThis, strm);
    pThis->iMaxFiles = iNewVal;
    pThis->iFileNumDigits = getNumberDigits(iNewVal);
    return RS_RET_OK;
}

static rsRetVal ATTR_NONNULL() strmSetFileNotFoundError(strm_t *const pThis, const int pFileNotFoundError) {
    ISOBJ_TYPE_assert(pThis, strm);
    pThis->fileNotFoundError = pFileNotFoundError;
    return RS_RET_OK;
}


/* set the stream's file prefix
 * The passed-in string is duplicated. So if the caller does not need
 * it any longer, it must free it.
 * rgerhards, 2008-01-09
 */
static rsRetVal strmSetFName(strm_t *pThis, uchar *pszName, size_t iLenName) {
    DEFiRet;

    assert(pThis != NULL);
    assert(pszName != NULL);

    if (iLenName < 1) ABORT_FINALIZE(RS_RET_FILE_PREFIX_MISSING);

    if (pThis->pszFName != NULL) free(pThis->pszFName);

    if ((pThis->pszFName = malloc(iLenName + 1)) == NULL) ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);

    memcpy(pThis->pszFName, pszName, iLenName + 1); /* always think about the \0! */
    pThis->lenFName = iLenName;

finalize_it:
    RETiRet;
}


/* set the stream's directory
 * The passed-in string is duplicated. So if the caller does not need
 * it any longer, it must free it.
 * rgerhards, 2008-01-09
 */
static rsRetVal strmSetDir(strm_t *pThis, uchar *pszDir, size_t iLenDir) {
    DEFiRet;

    assert(pThis != NULL);
    assert(pszDir != NULL);

    if (iLenDir < 1) ABORT_FINALIZE(RS_RET_FILE_PREFIX_MISSING);

    CHKmalloc(pThis->pszDir = malloc(iLenDir + 1));

    memcpy(pThis->pszDir, pszDir, iLenDir + 1); /* always think about the \0! */
    pThis->lenDir = iLenDir;

finalize_it:
    RETiRet;
}


/* support for data records
 * The stream class is able to write to multiple files. However, there are
 * situation (actually quite common), where a single data record should not
 * be split across files. This may be problematic if multiple stream write
 * calls are used to create the record. To support that, we provide the
 * bInRecord status variable. If it is set, no file spliting occurs. Once
 * it is set to 0, a check is done if a split is necessary and it then
 * happens. For a record-oriented caller, the proper sequence is:
 *
 * strmRecordBegin()
 * strmWrite...()
 * strmRecordEnd()
 *
 * Please note that records do not affect the writing of output buffers. They
 * are always written when full. The only thing affected is circular files
 * creation. So it is safe to write large records.
 *
 * IMPORTANT: RecordBegin() can not be nested! It is a programming error
 * if RecordBegin() is called while already in a record!
 *
 * rgerhards, 2008-01-10
 */
static rsRetVal strmRecordBegin(strm_t *pThis) {
    assert(pThis != NULL);
    assert(pThis->bInRecord == 0);
    pThis->bInRecord = 1;
    return RS_RET_OK;
}

static rsRetVal strmRecordEnd(strm_t *pThis) {
    DEFiRet;
    assert(pThis != NULL);
    assert(pThis->bInRecord == 1);

    pThis->bInRecord = 0;
    iRet = strmCheckNextOutputFile(pThis); /* check if we need to switch files */

    RETiRet;
}
/* end stream record support functions */


/* This method serializes a stream object. That means the whole
 * object is modified into text form. That text form is suitable for
 * later reconstruction of the object.
 * The most common use case for this method is the creation of an
 * on-disk representation of the message object.
 * We do not serialize the dynamic properties.
 * rgerhards, 2008-01-10
 */
static rsRetVal strmSerialize(strm_t *pThis, strm_t *pStrm) {
    DEFiRet;
    int i;
    int64 l;

    ISOBJ_TYPE_assert(pThis, strm);
    ISOBJ_TYPE_assert(pStrm, strm);

    strmFlushInternal(pThis, 0);
    CHKiRet(obj.BeginSerialize(pStrm, (obj_t *)pThis));

    objSerializeSCALAR(pStrm, iCurrFNum, INT); /* implicit cast is OK for persistance */
    objSerializePTR(pStrm, pszFName, PSZ);
    objSerializeSCALAR(pStrm, iMaxFiles, INT);
    objSerializeSCALAR(pStrm, bDeleteOnClose, INT);

    i = pThis->sType;
    objSerializeSCALAR_VAR(pStrm, sType, INT, i);

    i = pThis->tOperationsMode;
    objSerializeSCALAR_VAR(pStrm, tOperationsMode, INT, i);

    i = pThis->tOpenMode;
    objSerializeSCALAR_VAR(pStrm, tOpenMode, INT, i);

    l = pThis->iCurrOffs;
    objSerializeSCALAR_VAR(pStrm, iCurrOffs, INT64, l);

    l = pThis->inode;
    objSerializeSCALAR_VAR(pStrm, inode, INT64, l);

    l = pThis->strtOffs;
    objSerializeSCALAR_VAR(pStrm, strtOffs, INT64, l);

    dbgprintf("strmSerialize: pThis->prevLineSegment %p\n", pThis->prevLineSegment);
    if (pThis->prevLineSegment != NULL) {
        cstrFinalize(pThis->prevLineSegment);
        objSerializePTR(pStrm, prevLineSegment, CSTR);
    }

    if (pThis->prevMsgSegment != NULL) {
        cstrFinalize(pThis->prevMsgSegment);
        objSerializePTR(pStrm, prevMsgSegment, CSTR);
    }

    i = pThis->bPrevWasNL;
    objSerializeSCALAR_VAR(pStrm, bPrevWasNL, INT, i);

    CHKiRet(obj.EndSerialize(pStrm));

finalize_it:
    RETiRet;
}


/* duplicate a stream object excluding dynamic properties. This function is
 * primarily meant to provide a duplicate that later on can be used to access
 * the data. This is needed, for example, for a restart of the disk queue.
 * Note that ConstructFinalize() is NOT called. So our caller may change some
 * properties before finalizing things.
 * rgerhards, 2009-05-26
 */
static rsRetVal strmDup(strm_t *const pThis, strm_t **ppNew) {
    strm_t *pNew = NULL;
    DEFiRet;

    ISOBJ_TYPE_assert(pThis, strm);
    assert(ppNew != NULL);

    CHKiRet(strmConstruct(&pNew));
    pNew->sType = pThis->sType;
    pNew->iCurrFNum = pThis->iCurrFNum;
    CHKmalloc(pNew->pszFName = ustrdup(pThis->pszFName));
    pNew->lenFName = pThis->lenFName;
    CHKmalloc(pNew->pszDir = ustrdup(pThis->pszDir));
    pNew->lenDir = pThis->lenDir;
    pNew->tOperationsMode = pThis->tOperationsMode;
    pNew->tOpenMode = pThis->tOpenMode;
    pNew->bNoFollowFinal = pThis->bNoFollowFinal;
    pNew->bTrustedLinks = pThis->bTrustedLinks;
    pNew->bLinksByOwner = pThis->bLinksByOwner;
    pNew->bOwnerRequired = pThis->bOwnerRequired;
    pNew->ownerRequired = pThis->ownerRequired;
    pNew->compressionDriver = pThis->compressionDriver;
    pNew->iMaxFileSize = pThis->iMaxFileSize;
    pNew->iMaxFiles = pThis->iMaxFiles;
    pNew->iFileNumDigits = pThis->iFileNumDigits;
    pNew->bDeleteOnClose = pThis->bDeleteOnClose;
    pNew->iCurrOffs = pThis->iCurrOffs;

    *ppNew = pNew;
    pNew = NULL;

finalize_it:
    if (pNew != NULL) strmDestruct(&pNew);

    RETiRet;
}


static rsRetVal SetCompressionWorkers(strm_t *const pThis, int num_wrkrs) {
    ISOBJ_TYPE_assert(pThis, strm);
    if (num_wrkrs < 0) num_wrkrs = 1;
    pThis->zstd.num_wrkrs = num_wrkrs;
    return RS_RET_OK;
}


/* set a user write-counter. This counter is initialized to zero and
 * receives the number of bytes written. It is accurate only after a
 * flush(). This hook is provided as a means to control disk size usage.
 * The pointer must be valid at all times (so if it is on the stack, be sure
 * to remove it when you exit the function). Pointers are removed by
 * calling strmSetWCntr() with a NULL param. Only one pointer is settable,
 * any new set overwrites the previous one.
 * rgerhards, 2008-02-27
 */
static rsRetVal strmSetWCntr(strm_t *pThis, number_t *pWCnt) {
    DEFiRet;

    ISOBJ_TYPE_assert(pThis, strm);

    if (pWCnt != NULL) *pWCnt = 0;
    pThis->pUsrWCntr = pWCnt;

    RETiRet;
}


#include "stringbuf.h"

/* This function can be used as a generic way to set properties.
 * rgerhards, 2008-01-11
 */
#define isProp(name) !rsCStrSzStrCmp(pProp->pcsName, UCHAR_CONSTANT(name), sizeof(name) - 1)
static rsRetVal strmSetProperty(strm_t *pThis, var_t *pProp) {
    DEFiRet;

    ISOBJ_TYPE_assert(pThis, strm);
    assert(pProp != NULL);

    if (isProp("sType")) {
        CHKiRet(strmSetsType(pThis, (strmType_t)pProp->val.num));
    } else if (isProp("iCurrFNum")) {
        pThis->iCurrFNum = (unsigned)pProp->val.num;
    } else if (isProp("pszFName")) {
        CHKiRet(strmSetFName(pThis, rsCStrGetSzStrNoNULL(pProp->val.pStr), rsCStrLen(pProp->val.pStr)));
    } else if (isProp("tOperationsMode")) {
        CHKiRet(strmSettOperationsMode(pThis, pProp->val.num));
    } else if (isProp("tOpenMode")) {
        CHKiRet(strmSettOpenMode(pThis, pProp->val.num));
    } else if (isProp("iCurrOffs")) {
        pThis->iCurrOffs = pProp->val.num;
    } else if (isProp("inode")) {
        pThis->inode = (ino_t)pProp->val.num;
    } else if (isProp("strtOffs")) {
        pThis->strtOffs = pProp->val.num;
    } else if (isProp("iMaxFileSize")) {
        CHKiRet(strmSetiMaxFileSize(pThis, pProp->val.num));
    } else if (isProp("fileNotFoundError")) {
        CHKiRet(strmSetFileNotFoundError(pThis, pProp->val.num));
    } else if (isProp("iMaxFiles")) {
        CHKiRet(strmSetiMaxFiles(pThis, pProp->val.num));
    } else if (isProp("iFileNumDigits")) {
        CHKiRet(strmSetiFileNumDigits(pThis, pProp->val.num));
    } else if (isProp("bDeleteOnClose")) {
        CHKiRet(strmSetbDeleteOnClose(pThis, pProp->val.num));
    } else if (isProp("prevLineSegment")) {
        CHKiRet(rsCStrConstructFromCStr(&pThis->prevLineSegment, pProp->val.pStr));
    } else if (isProp("prevMsgSegment")) {
        CHKiRet(rsCStrConstructFromCStr(&pThis->prevMsgSegment, pProp->val.pStr));
    } else if (isProp("bPrevWasNL")) {
        pThis->bPrevWasNL = (sbool)pProp->val.num;
    }

finalize_it:
    RETiRet;
}
#undef isProp


/* return the current offset inside the stream. Note that on two consequtive calls, the offset
 * reported on the second call may actually be lower than on the first call. This is due to
 * file circulation. A caller must deal with that. -- rgerhards, 2008-01-30
 */
static rsRetVal strmGetCurrOffset(strm_t *pThis, int64 *pOffs) {
    DEFiRet;

    ISOBJ_TYPE_assert(pThis, strm);
    assert(pOffs != NULL);

    *pOffs = pThis->iCurrOffs;

    RETiRet;
}

static rsRetVal strmSync(strm_t *pStrmDest, const strm_t *pStrmSrc) {
    DEFiRet;

    ISOBJ_TYPE_assert(pStrmDest, strm);
    ISOBJ_TYPE_assert(pStrmSrc, strm);

    pStrmDest->iCurrFNum = pStrmSrc->iCurrFNum;
    pStrmDest->iCurrOffs = pStrmSrc->iCurrOffs;
    pStrmDest->strtOffs = pStrmSrc->strtOffs;

    RETiRet;
}


/* queryInterface function
 * rgerhards, 2008-02-29
 */
BEGINobjQueryInterface(strm)
    CODESTARTobjQueryInterface(strm);
    if (pIf->ifVersion != strmCURR_IF_VERSION) { /* check for current version, increment on each change */
        ABORT_FINALIZE(RS_RET_INTERFACE_NOT_SUPPORTED);
    }

    /* ok, we have the right interface, so let's fill it
     * Please note that we may also do some backwards-compatibility
     * work here (if we can support an older interface version - that,
     * of course, also affects the "if" above).
     */
    pIf->Construct = strmConstruct;
    pIf->ConstructFinalize = strmConstructFinalize;
    pIf->Destruct = strmDestruct;
    pIf->ReadChar = strmReadChar;
    pIf->UnreadChar = strmUnreadChar;
    pIf->ReadLine = strmReadLine;
    pIf->SeekCurrOffs = strmSeekCurrOffs;
    pIf->Write = strmWrite;
    pIf->WriteChar = strmWriteChar;
    pIf->WriteLong = strmWriteLong;
    pIf->SetFName = strmSetFName;
    pIf->SetFileNotFoundError = strmSetFileNotFoundError;
    pIf->SetDir = strmSetDir;
    pIf->Flush = strmFlush;
    pIf->RecordBegin = strmRecordBegin;
    pIf->RecordEnd = strmRecordEnd;
    pIf->Serialize = strmSerialize;
    pIf->GetCurrOffset = strmGetCurrOffset;
    pIf->Dup = strmDup;
    pIf->Sync = strmSync;
    pIf->SetCompressionWorkers = SetCompressionWorkers;
    pIf->SetWCntr = strmSetWCntr;
    pIf->CheckFileChange = CheckFileChange;
    /* set methods */
    pIf->SetbDeleteOnClose = strmSetbDeleteOnClose;
    pIf->SetiMaxFileSize = strmSetiMaxFileSize;
    pIf->SetiMaxFiles = strmSetiMaxFiles;
    pIf->SetiFileNumDigits = strmSetiFileNumDigits;
    pIf->SettOperationsMode = strmSettOperationsMode;
    pIf->SettOpenMode = strmSettOpenMode;
    pIf->SetbNoFollowFinal = strmSetbNoFollowFinal;
    pIf->SetbTrustedLinks = strmSetbTrustedLinks;
    pIf->SetcompressionDriver = strmSetcompressionDriver;
    pIf->SetsType = strmSetsType;
    pIf->SetiZipLevel = strmSetiZipLevel;
    pIf->SetbVeryReliableZip = strmSetbVeryReliableZip;
    pIf->SetbSync = strmSetbSync;
    pIf->SetbReopenOnTruncate = strmSetbReopenOnTruncate;
    pIf->SetsIOBufSize = strmSetsIOBufSize;
    pIf->SetiSizeLimit = strmSetiSizeLimit;
    pIf->SetiFlushInterval = strmSetiFlushInterval;
    pIf->SetpszSizeLimitCmd = strmSetpszSizeLimitCmd;
    pIf->SetbSizeLimitCmdPassFileName = strmSetbSizeLimitCmdPassFileName;
    pIf->Setcryprov = strmSetcryprov;
    pIf->SetcryprovData = strmSetcryprovData;
finalize_it:
ENDobjQueryInterface(strm)


/* Initialize the stream class. Must be called as the very first method
 * before anything else is called inside this class.
 * rgerhards, 2008-01-09
 */
BEGINObjClassInit(strm, 1, OBJ_IS_CORE_MODULE)
    /* request objects we use */

    OBJSetMethodHandler(objMethod_SERIALIZE, strmSerialize);
    OBJSetMethodHandler(objMethod_SETPROPERTY, strmSetProperty);
    OBJSetMethodHandler(objMethod_CONSTRUCTION_FINALIZER, strmConstructFinalize);
ENDObjClassInit(strm)
