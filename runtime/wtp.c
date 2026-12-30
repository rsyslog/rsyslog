/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* wtp.c
 *
 * This file implements the worker thread pool (wtp) class.
 *
 * File begun on 2008-01-20 by RGerhards
 *
 * There is some in-depth documentation available in doc/dev_queue.html
 * (and in the web doc set on https://www.rsyslog.com/doc/). Be sure to read it
 * if you are getting acquainted to the object.
 *
 * Copyright 2008-2026 Rainer Gerhards and Adiscon GmbH.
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
#include <assert.h>
#include <signal.h>
#include <pthread.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <atomic.h>
#ifdef HAVE_SYS_PRCTL_H
    #include <sys/prctl.h>
#endif

#include "rsyslog.h"
#include "stringbuf.h"
#include "srUtils.h"
#include "wtp.h"
#include "wti.h"
#include "obj.h"
#include "unicode-helper.h"
#include "glbl.h"
#include "errmsg.h"

/* static data */
DEFobjStaticHelpers;
DEFobjCurrIf(glbl)

    /* forward-definitions */

    /* methods */

    /* get the header for debug messages
     * The caller must NOT free or otherwise modify the returned string!
     */
    static uchar *wtpGetDbgHdr(wtp_t *pThis) {
    ISOBJ_TYPE_assert(pThis, wtp);

    if (pThis->pszDbgHdr == NULL)
        return (uchar *)"wtp"; /* should not normally happen */
    else
        return pThis->pszDbgHdr;
}


/* Not implemented dummy function for constructor */
static rsRetVal NotImplementedDummy_voidp_int(__attribute__((unused)) void *p1, __attribute__((unused)) int p2) {
    return RS_RET_NOT_IMPLEMENTED;
}
static rsRetVal NotImplementedDummy_voidp_intp(__attribute__((unused)) void *p1, __attribute__((unused)) int *p2) {
    return RS_RET_NOT_IMPLEMENTED;
}
static rsRetVal NotImplementedDummy_voidp_voidp(__attribute__((unused)) void *p1, __attribute__((unused)) void *p2) {
    return RS_RET_NOT_IMPLEMENTED;
}
static rsRetVal NotImplementedDummy_voidp_wti_tp(__attribute__((unused)) void *p1, __attribute__((unused)) wti_t *p2) {
    return RS_RET_NOT_IMPLEMENTED;
}
/* Standard-Constructor for the wtp object
 */
BEGINobjConstruct(wtp) /* be sure to specify the object type also in END macro! */
    pThis->toFirstWrkShutdown = -2;
    pthread_mutex_init(&pThis->mutWtp, NULL);
    pthread_cond_init(&pThis->condThrdInitDone, NULL);
    pthread_cond_init(&pThis->condThrdTrm, NULL);
    pthread_attr_init(&pThis->attrThrd);
    /* Use the same stack size as all other rsyslog threads. Without it,
     * workers get the libc default, which is only 128 KiB on musl (Alpine)
     * and too small for some output paths, e.g. omrelp with debug output
     * (issue #7667).
     */
    size_t stack_size;
    if (pthread_attr_getstacksize(&default_thread_attr, &stack_size) == 0) {
        pthread_attr_setstacksize(&pThis->attrThrd, stack_size);
    }
    /* Set thread scheduling policy to default */
#ifdef HAVE_PTHREAD_SETSCHEDPARAM
    pthread_attr_setschedpolicy(&pThis->attrThrd, default_thr_sched_policy);
    pthread_attr_setschedparam(&pThis->attrThrd, &default_sched_param);
    pthread_attr_setinheritsched(&pThis->attrThrd, PTHREAD_EXPLICIT_SCHED);
#endif
    /* set all function pointers to "not implemented" dummy so that we can safely call them */
    pThis->pfChkStopWrkr = (rsRetVal(*)(void *, int))NotImplementedDummy_voidp_int;
    pThis->pfGetDeqBatchSize = (rsRetVal(*)(void *, int *))NotImplementedDummy_voidp_intp;
    pThis->pfDoWork = (rsRetVal(*)(void *, void *))NotImplementedDummy_voidp_voidp;
    pThis->pfObjProcessed = (rsRetVal(*)(void *, wti_t *))NotImplementedDummy_voidp_wti_tp;
    INIT_ATOMIC_HELPER_MUT(pThis->mutCurNumWrkThrd);
    INIT_ATOMIC_HELPER_MUT(pThis->mutWtpState);
ENDobjConstruct(wtp)


/* Construction finalizer
 * rgerhards, 2008-01-17
 */
rsRetVal wtpConstructFinalize(wtp_t *pThis) {
    DEFiRet;
    int i;
    uchar pszBuf[64];
    size_t lenBuf;
    wti_t *pWti;

    ISOBJ_TYPE_assert(pThis, wtp);

    DBGPRINTF("%s: finalizing construction of worker thread pool (numworkerThreads %d)\n", wtpGetDbgHdr(pThis),
              pThis->iNumWorkerThreads);
    /* alloc and construct workers - this can only be done in finalizer as we previously do
     * not know the max number of workers
     */
    CHKmalloc(pThis->pWrkr = calloc((size_t)pThis->iNumWorkerThreads, sizeof(wti_t *)));

    for (i = 0; i < pThis->iNumWorkerThreads; ++i) {
        CHKiRet(wtiConstruct(&pThis->pWrkr[i]));
#ifdef ENABLE_TESTBENCH
        /* Fail after one complete slot and one constructed slot, or inside
         * a one-slot frontend pool after an earlier FE completed. Matching the
         * named pool keeps unrelated earlier graph nodes fully initialized. */
        const char *const fault = getenv("RSYSLOG_LOCAL_QUEUE_TEST_STARTUP_POOL");
        if ((i == 1 || (i == 0 && pThis->iNumWorkerThreads == 1)) && fault != NULL &&
            !strcmp(fault, (const char *)wtpGetDbgHdr(pThis))) {
            fprintf(stderr, "local queue test fault: startup-pool %s\n", fault);
            ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
        }
#endif
        pWti = pThis->pWrkr[i];
        lenBuf = snprintf((char *)pszBuf, sizeof(pszBuf), "%.*s/w%d",
                          (int)(sizeof(pszBuf) - 6), /* leave 6 chars for \0, "/w" and number: */
                          wtpGetDbgHdr(pThis), i);
        if (lenBuf >= sizeof(pszBuf)) {
            LogError(0, RS_RET_INTERNAL_ERROR,
                     "%s:%d debug header too long: %zd - in "
                     "thory this cannot happen - truncating",
                     __FILE__, __LINE__, lenBuf);
            lenBuf = sizeof(pszBuf) - 1;
            pszBuf[lenBuf] = '\0';
        }
        CHKiRet(wtiSetDbgHdr(pWti, pszBuf, lenBuf));
        CHKiRet(wtiSetpWtp(pWti, pThis));
        pWti->workerIndex = i;
        CHKiRet(wtiConstructFinalize(pWti));
    }

    pThis->workers_ready = 1;

finalize_it:
    if (iRet != RS_RET_OK && pThis->pWrkr != NULL) {
        /* No worker can run before finalization succeeds. Dispose both fully
         * finalized slots and the current partially constructed WTI exactly
         * once; shutdown helpers must not inspect this incomplete array. */
        for (i = 0; i < pThis->iNumWorkerThreads; ++i)
            if (pThis->pWrkr[i] != NULL) wtiDestruct(&pThis->pWrkr[i]);
        free(pThis->pWrkr);
        pThis->pWrkr = NULL;
    }
    RETiRet;
}


/* Destructor */
BEGINobjDestruct(wtp) /* be sure to specify the object type also in END and CODESTART macros! */
    int i;
    CODESTARTobjDestruct(wtp);
    d_pthread_mutex_lock(&pThis->mutWtp); /* make sure nobody is still using the mutex */
    assert(pThis->iCurNumWrkThrd == 0);

    /* destruct workers */
    if (pThis->pWrkr != NULL) {
        for (i = 0; i < pThis->iNumWorkerThreads; ++i) {
            if (pThis->pWrkr[i] != NULL) wtiDestruct(&pThis->pWrkr[i]);
        }
    }

    free(pThis->pWrkr);
    pThis->pWrkr = NULL;

    /* actual destruction */
    d_pthread_mutex_unlock(&pThis->mutWtp);
    pthread_cond_destroy(&pThis->condThrdTrm);
    pthread_cond_destroy(&pThis->condThrdInitDone);
    pthread_mutex_destroy(&pThis->mutWtp);
    pthread_attr_destroy(&pThis->attrThrd);
    DESTROY_ATOMIC_HELPER_MUT(pThis->mutCurNumWrkThrd);
    DESTROY_ATOMIC_HELPER_MUT(pThis->mutWtpState);

    free(pThis->pszDbgHdr);
ENDobjDestruct(wtp)


/* Set worker thread pool state. -- rgerhards, 2008-01-21
 *
 * This function is called from multiple contexts:
 *   1. During shutdown (wtpShutdownAll, queue destructor)
 *   2. During persistence mode changes (queuePersist)
 *
 * IMPORTANT: Uses atomic store because worker threads read wtpState atomically
 * in wtpChkStopWrkr(). Mixing plain stores with atomic loads violates the C11
 * memory model and creates undefined behavior.
 *
 * The atomic store ensures:
 *   - Immediate visibility to all worker threads
 *   - SHUTDOWN_IMMEDIATE is seen without delay
 *   - Proper memory barriers on all architectures (including ARM)
 *
 * rgerhards, 2008-01-21
 */
rsRetVal wtpSetState(wtp_t *pThis, wtpState_t iNewState) {
    ISOBJ_TYPE_assert(pThis, wtp);
    ATOMIC_STORE_32BIT((int *)&pThis->wtpState, &pThis->mutWtpState, iNewState);
    return RS_RET_OK;
}

/* join terminated worker threads */
static void ATTR_NONNULL() wtpJoinTerminatedWrkr(wtp_t *const pThis) {
    int i;
    for (i = 0; i < pThis->iNumWorkerThreads; ++i) {
        wtiJoinThrd(pThis->pWrkr[i]);
    }
}


/* check if the worker shall shutdown (1 = yes, 0 = no)
 * Note: there may be two mutexes locked, the bLockUsrMutex is the one in our "user"
 * (e.g. the queue clas)
 * rgerhards, 2008-01-21
 */
rsRetVal wtpChkStopWrkr(wtp_t *pThis, int bLockUsrMutex) {
    DEFiRet;
    wtpState_t wtpState;

    ISOBJ_TYPE_assert(pThis, wtp);
    /* we need a consistent value, but it doesn't really matter if it is changed
     * right after the load - then we simply do one more iteration in the worker
     */
    wtpState = (wtpState_t)ATOMIC_LOAD_32BIT((int *)&pThis->wtpState, &pThis->mutWtpState);

    if (wtpState == wtpState_SHUTDOWN_IMMEDIATE) {
        ABORT_FINALIZE(RS_RET_TERMINATE_NOW);
    } else if (wtpState == wtpState_SHUTDOWN) {
        ABORT_FINALIZE(RS_RET_TERMINATE_WHEN_IDLE);
    }

    /* try customer handler if one was set and we do not yet have a definite result */
    if (pThis->pfChkStopWrkr != NULL) {
        iRet = pThis->pfChkStopWrkr(pThis->pUsr, bLockUsrMutex);
    }

finalize_it:
    RETiRet;
}


PRAGMA_DIAGNOSTIC_PUSH
PRAGMA_IGNORE_Wempty_body
    /* Send a shutdown command to all workers and see if they terminate.
     * A timeout may be specified. This function may also be called with
     * the current number of workers being 0, in which case it does not
     * shut down any worker.
     * rgerhards, 2008-01-14
     */
    rsRetVal
    ATTR_NONNULL() wtpShutdownAll(wtp_t *pThis, wtpState_t tShutdownCmd, struct timespec *ptTimeout) {
    DEFiRet;
    int bTimedOut;
    int i;

    ISOBJ_TYPE_assert(pThis, wtp);
    if (!pThis->workers_ready) return RS_RET_OK;

    /* lock mutex to prevent races (may otherwise happen during idle processing and such...) */
    d_pthread_mutex_lock(pThis->pmutUsr);
    wtpSetState(pThis, tShutdownCmd);
    /* awake workers in retry loop */
    for (i = 0; i < pThis->iNumWorkerThreads; ++i) {
        wtpJoinTerminatedWrkr(pThis);
        pthread_cond_signal(&pThis->pWrkr[i]->pcondBusy);
        wtiWakeupThrd(pThis->pWrkr[i]);
    }
    d_pthread_mutex_unlock(pThis->pmutUsr);

    /* wait for worker thread termination */
    d_pthread_mutex_lock(&pThis->mutWtp);
    pthread_cleanup_push(mutexCancelCleanup, &pThis->mutWtp);
    bTimedOut = 0;
    /* Use atomic read for consistency - iCurNumWrkThrd is updated atomically by
     * worker threads. Even though we hold mutWtp, workers update this counter
     * atomically, so we must read it atomically to ensure we see the latest value.
     */
    while (ATOMIC_LOAD_32BIT(&pThis->iCurNumWrkThrd, &pThis->mutCurNumWrkThrd) > 0 && !bTimedOut) {
        wtpJoinTerminatedWrkr(pThis);
        DBGPRINTF("%s: waiting %ldms on worker thread termination, %d still running\n", wtpGetDbgHdr(pThis),
                  timeoutVal(ptTimeout), ATOMIC_LOAD_32BIT_RELAXED(&pThis->iCurNumWrkThrd, &pThis->mutCurNumWrkThrd));

        if (d_pthread_cond_timedwait(&pThis->condThrdTrm, &pThis->mutWtp, ptTimeout) != 0) {
            DBGPRINTF("%s: timeout waiting on worker thread termination\n", wtpGetDbgHdr(pThis));
            bTimedOut = 1; /* we exit the loop on timeout */
        }

        /* awake workers in retry loop */
        for (i = 0; i < pThis->iNumWorkerThreads; ++i) {
            wtiWakeupThrd(pThis->pWrkr[i]);
        }
    }
    /* The final worker can transition to WAIT_JOIN and decrement the active
     * count to zero just before the loop exits. Join it now so destructors see
     * the stable STOPPED state instead of a joinable terminated worker. */
    wtpJoinTerminatedWrkr(pThis);
    pthread_cleanup_pop(1);

    if (bTimedOut) iRet = RS_RET_TIMED_OUT;

    RETiRet;
}
PRAGMA_DIAGNOSTIC_POP


/* Unconditionally cancel all running worker threads.
 * rgerhards, 2008-01-14
 */
rsRetVal ATTR_NONNULL() wtpCancelAll(wtp_t *pThis, const uchar *const cancelobj) {
    DEFiRet;
    int i;

    ISOBJ_TYPE_assert(pThis, wtp);
    if (!pThis->workers_ready) return RS_RET_OK;

    /* go through all workers and cancel those that are active */
    for (i = 0; i < pThis->iNumWorkerThreads; ++i) {
        wtiCancelThrd(pThis->pWrkr[i], cancelobj);
    }

    RETiRet;
}

/* Local families never pass monotonic timestamps to the legacy realtime
 * condition. Selection happens before publication of the pool to any thread. */
rsRetVal wtpUseMonotonicTermination(wtp_t *const pThis) {
#if defined(_POSIX_CLOCK_SELECTION) && _POSIX_CLOCK_SELECTION >= 0
    pthread_condattr_t attr;
    int ret;
    if (pThis->pWrkr != NULL || pThis->iCurNumWrkThrd != 0) return RS_RET_PARAM_ERROR;
    if (pthread_condattr_init(&attr) != 0) return RS_RET_ERR;
    ret = pthread_condattr_setclock(&attr, CLOCK_MONOTONIC);
    if (ret == 0) {
        ret = pthread_cond_destroy(&pThis->condThrdTrm);
        if (ret == 0) {
            ret = pthread_cond_init(&pThis->condThrdTrm, &attr);
            if (ret != 0) pthread_cond_init(&pThis->condThrdTrm, NULL);
        }
    }
    pthread_condattr_destroy(&attr);
    if (ret != 0) return RS_RET_ERR;
    pThis->monotonicTermination = 1;
    return RS_RET_OK;
#else
    (void)pThis;
    return RS_RET_NOT_IMPLEMENTED;
#endif
}

rsRetVal wtpRequestShutdown(wtp_t *const pThis, const wtpState_t command) {
    if (!pThis->workers_ready) return RS_RET_OK;
    d_pthread_mutex_lock(pThis->pmutUsr);
    wtpSetState(pThis, command);
    wtpWakeupAllWrkr(pThis);
    for (int i = 0; i < pThis->iNumWorkerThreads; ++i) wtiWakeupThrd(pThis->pWrkr[i]);
    d_pthread_mutex_unlock(pThis->pmutUsr);
    return RS_RET_OK;
}

/* The local family has already exhausted its shared cooperative phase.
 * Request every cancellation before joining any worker: the legacy helper
 * waits and joins each slot and would serialize another grace period per FE.
 * mutWtp keeps each pthread ID owned until its request is issued; startup and
 * terminal WAIT_JOIN publication use the same mutex. No logging, sleep or join
 * may reenter a queue or wait for worker cleanup while holding this mutex. */
rsRetVal wtpRequestCancelAll(wtp_t *const pThis) {
    if (!pThis->workers_ready) return RS_RET_OK;
    rsRetVal result = RS_RET_OK;
    if (!pThis->monotonicTermination) return RS_RET_PARAM_ERROR;
    d_pthread_mutex_lock(&pThis->mutWtp);
    for (int i = 0; i < pThis->iNumWorkerThreads; ++i) {
        wti_t *const worker = pThis->pWrkr[i];
        const int state = wtiGetState(worker);
        if (state == WRKTHRD_RUNNING || state == WRKTHRD_INITIALIZING) {
            const int cancelResult = pthread_cancel(worker->thrdID);
            const int signalResult = pthread_kill(worker->thrdID, SIGTTIN);
            if ((cancelResult != 0 && cancelResult != ESRCH) || (signalResult != 0 && signalResult != ESRCH))
                result = RS_RET_ERR;
        }
    }
    d_pthread_mutex_unlock(&pThis->mutWtp);
    return result;
}

/* NULL deadline is reserved for joining after cancellation: resource lifetime
 * cannot be bounded by a policy deadline while a callback still executes. */
rsRetVal wtpWaitShutdownUntil(wtp_t *const pThis, const struct timespec *const deadline) {
    if (!pThis->workers_ready) return RS_RET_OK;
    int ret = 0;
    if (!pThis->monotonicTermination) return RS_RET_PARAM_ERROR;
    d_pthread_mutex_lock(&pThis->mutWtp);
    while (ATOMIC_LOAD_32BIT(&pThis->iCurNumWrkThrd, &pThis->mutCurNumWrkThrd) != 0 && ret == 0) {
        ret = deadline == NULL ? pthread_cond_wait(&pThis->condThrdTrm, &pThis->mutWtp)
                               : pthread_cond_timedwait(&pThis->condThrdTrm, &pThis->mutWtp, deadline);
    }
    wtpJoinTerminatedWrkr(pThis);
    d_pthread_mutex_unlock(&pThis->mutWtp);
    return ret == 0 ? RS_RET_OK : ret == ETIMEDOUT ? RS_RET_TIMED_OUT : RS_RET_ERR;
}


/* this function contains shared code for both regular worker shutdown as
 * well as shutdown via cancellation. We can not simply use pthread_cleanup_pop(1)
 * as this introduces a race in the debug system (RETiRet system).
 * rgerhards, 2009-10-26
 */
static int wtpWrkrPublishTerminated(wti_t *pWti) {
    wtp_t *pThis;

    ISOBJ_TYPE_assert(pWti, wti);
    pThis = pWti->pWtp;
    ISOBJ_TYPE_assert(pThis, wtp);

    // TESTBENCH bughunt - remove when done! 2018-11-05 rgerhards
    if (dbgTimeoutToStderr) {
        fprintf(stderr, "rsyslog debug: %s: enter WrkrExecCleanup\n", wtiGetDbgHdr(pWti));
    }
    /* the order of the next two statements is important! */
    wtiSetState(pWti, WRKTHRD_WAIT_JOIN);
    ATOMIC_DEC(&pThis->iCurNumWrkThrd, &pThis->mutCurNumWrkThrd);

    /* note: numWorkersNow is only for message generation, so we do not try
     * hard to get it 100% accurate (as curently done, it is not).
     */
    const int numWorkersNow = ATOMIC_LOAD_32BIT_RELAXED(&pThis->iCurNumWrkThrd, &pThis->mutCurNumWrkThrd);
    /* Name the worker in the message text: the debug-line thread prefix is
     * not reliable under concurrency, and tests key on this line.
     */
    DBGPRINTF("%s: Worker thread %lx, terminated, num workers now %d\n", wtiGetDbgHdr(pWti), (unsigned long)pWti,
              numWorkersNow);
    return numWorkersNow;
}

static void wtpWrkrLogTerminated(wti_t *pWti, const int numWorkersNow) {
    wtp_t *const pThis = pWti->pWtp;

    /* Local terminal publication must remain under mutWtp until broadcast.
     * Emitting a queue message here could recurse into that local BE/pool.
     * Debug output and the explicit local lifetime counters remain available. */
    if (numWorkersNow > 0 && !pThis->monotonicTermination) {
        // TODO: did the thread ID experiment (pthread_self) work out? rgerhards, 2024-07-25
        LogMsg(0, RS_RET_OPERATION_STATUS, LOG_INFO,
               "%s: worker thread %lx (%" PRIuPTR ") terminated, now %d active worker threads", wtpGetDbgHdr(pThis),
               (unsigned long)pWti, (uintptr_t)pthread_self(), numWorkersNow);
    }
}

static void wtpWrkrExecCleanup(wti_t *pWti) {
    wtpWrkrLogTerminated(pWti, wtpWrkrPublishTerminated(pWti));
}

#ifdef ENABLE_TESTBENCH
static void wtpTestRemoveWorkerExitMarker(void *const marker) {
    if (marker != NULL) unlink((const char *)marker);
}

/* Widen the window between a worker leaving its queue loop and publishing
 * WAIT_JOIN, so tests can deterministically hit worker-start advice while the
 * only slot of a pool is exiting. The pool is selected by a substring of its
 * debug header, e.g. ":DAwpool" for disk-assisted transfer pools. The delay
 * ends early once the pool leaves the RUNNING state. An opt-in marker and
 * wait-for-shutdown mode let shutdown tests hold an exiting DA transfer
 * worker until the queue is stopped; marker I/O cannot block worker exit.
 */
static void wtpTestDelayWorkerExit(wtp_t *const pThis) {
    const char *const pool = getenv("RSYSLOG_TESTBENCH_WORKER_EXIT_DELAY_POOL");
    if (pool == NULL || *pool == '\0' || strstr((const char *)wtpGetDbgHdr(pThis), pool) == NULL) return;
    const char *volatile marker = getenv("RSYSLOG_TESTBENCH_WORKER_EXIT_ACTIVE_FILE");
    int markerFd = -1;
    if (marker != NULL && *marker != '\0') {
        markerFd = open(marker, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
        if (markerFd >= 0 && write(markerFd, "active\n", sizeof("active\n") - 1) != sizeof("active\n") - 1) {
            unlink(marker);
        }
        if (markerFd >= 0) close(markerFd);
    }
    const char *const waitForShutdown = getenv("RSYSLOG_TESTBENCH_WORKER_EXIT_WAIT_FOR_SHUTDOWN");
    pthread_cleanup_push(wtpTestRemoveWorkerExitMarker, markerFd >= 0 ? (void *)marker : NULL);
    if (waitForShutdown != NULL && *waitForShutdown != '\0') {
        while (ATOMIC_LOAD_32BIT((int *)&pThis->wtpState, &pThis->mutWtpState) == wtpState_RUNNING) {
            srSleep(0, 10000);
        }
    } else {
        const char *const delay = getenv("RSYSLOG_TESTBENCH_WORKER_EXIT_DELAY_MS");
        long ms = delay == NULL ? 500 : strtol(delay, NULL, 10);
        if (ms > 60000) ms = 60000;
        /* Only widen the runtime window: stop delaying once shutdown begins so
         * the hook does not also stretch worker termination past queue timeouts. */
        for (; ms > 0; ms -= 10) {
            if (ATOMIC_LOAD_32BIT((int *)&pThis->wtpState, &pThis->mutWtpState) != wtpState_RUNNING) break;
            srSleep(0, 10000);
        }
    }
    pthread_cleanup_pop(1);
}
#endif


/* cancellation cleanup handler for executing worker decrements the worker counter.
 * rgerhards, 2009-07-20
 */
static void wtpWrkrExecCancelCleanup(void *arg) {
    wti_t *pWti = (wti_t *)arg;
    wtp_t *pThis;
    sigset_t sigSet;

    ISOBJ_TYPE_assert(pWti, wti);
    pThis = pWti->pWtp;
    ISOBJ_TYPE_assert(pThis, wtp);
    DBGPRINTF("%s: Worker thread %lx requested to be cancelled.\n", wtpGetDbgHdr(pThis), (unsigned long)pWti);

    d_pthread_mutex_lock(pThis->pmutUsr);
    wtiMarkExiting(pWti);
    d_pthread_mutex_unlock(pThis->pmutUsr);
    /* Local monotonic waiters test the active count under mutWtp. Pair the
     * cancellation transition with that mutex to prevent a lost final wake. */
    if (pThis->monotonicTermination) d_pthread_mutex_lock(&pThis->mutWtp);
    wtpWrkrExecCleanup(pWti);
    pthread_cond_broadcast(&pThis->condThrdTrm);
    if (pThis->monotonicTermination) d_pthread_mutex_unlock(&pThis->mutWtp);

    /* wtiCancelThrd() sends SIGTTIN right after pthread_cancel(), so the signal
     * can hit this thread while it is already ending. It has no purpose any more
     * then, and ThreadSanitizer aborts the process when a handler runs in a
     * thread it has already finished. So do not accept it from here on. This is
     * the last step, because a thread created above would inherit the mask.
     */
    sigemptyset(&sigSet);
    sigaddset(&sigSet, SIGTTIN);
    pthread_sigmask(SIG_BLOCK, &sigSet, NULL);
}


/* wtp worker shell. This is started and calls into the actual
 * wti worker.
 * rgerhards, 2008-01-21
 */
PRAGMA_DIAGNOSTIC_PUSH
PRAGMA_IGNORE_Wempty_body static void *wtpWorker(
    void *arg) /* the arg is actually a wti object, even though we are in wtp! */
{
    wti_t *pWti = (wti_t *)arg;
    wtp_t *pThis;
    sigset_t sigSet;
#if defined(HAVE_PRCTL) && defined(PR_SET_NAME)
    uchar *pszDbgHdr;
    uchar thrdName[32] = "rs:";
#endif

    ISOBJ_TYPE_assert(pWti, wti);
    pThis = pWti->pWtp;
    ISOBJ_TYPE_assert(pThis, wtp);

    /* block all signals except SIGTTIN and SIGSEGV */
    sigfillset(&sigSet);
    sigdelset(&sigSet, SIGTTIN);
    sigdelset(&sigSet, SIGSEGV);
    pthread_sigmask(SIG_BLOCK, &sigSet, NULL);

    /* Avoid a startup race: cancellation can be requested very early during
     * shutdown. If that happens before our cleanup handler is registered,
     * the thread can exit without transitioning state to WAIT_JOIN.
     * Keep cancellation disabled until cleanup registration is complete.
     */
    pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, NULL);
    pthread_cleanup_push(wtpWrkrExecCancelCleanup, pWti);

#if defined(HAVE_PRCTL) && defined(PR_SET_NAME)
    /* set thread name - we ignore if the call fails, has no harsh consequences... */
    pszDbgHdr = wtpGetDbgHdr(pThis);
    ustrncpy(thrdName + 3, pszDbgHdr, 20);
    if (prctl(PR_SET_NAME, thrdName, 0, 0, 0) != 0) {
        DBGPRINTF("prctl failed, not setting thread name for '%s'\n", wtpGetDbgHdr(pThis));
    }
    dbgOutputTID((char *)thrdName);
#endif

    // TESTBENCH bughunt - remove when done! 2018-11-05 rgerhards
    if (dbgTimeoutToStderr) {
        fprintf(stderr, "rsyslog debug: %s: worker %p started\n", wtpGetDbgHdr(pThis), pThis);
    }
    /* let the parent know we're done with initialization */
    d_pthread_mutex_lock(&pThis->mutWtp);
    /* Startup invariant: once a worker is visible as RUNNING, cancellation
     * cleanup is already installed and will transition it to WAIT_JOIN.
     */
    wtiSetState(pWti, WRKTHRD_RUNNING);
    pthread_cond_broadcast(&pThis->condThrdInitDone);
    d_pthread_mutex_unlock(&pThis->mutWtp);

    /* wtiWorker() returns with this slot marked exiting and pmutUsr released.
     * Until WAIT_JOIN is published the slot can be neither started nor
     * signalled, so wtpAdviseMaxWorkers() hands any start it needs to this
     * thread as a restart request. Check for it under pmutUsr and keep that
     * mutex until WAIT_JOIN is visible: advice then either sees the request
     * consumed here or a joinable slot it can start. No start is lost.
     */
    while (1) {
        wtiWorker(pWti);
#ifdef ENABLE_TESTBENCH
        wtpTestDelayWorkerExit(pThis);
#endif
        d_pthread_mutex_lock(pThis->pmutUsr);
        if (!wtiConsumeRestartRequest(pWti)) break;
        d_pthread_mutex_unlock(pThis->pmutUsr);
        DBGPRINTF("%s: worker %p resumes on start advice received while exiting\n", wtpGetDbgHdr(pThis), (void *)pWti);
    }
    pthread_cleanup_pop(0);
    /* Lock order pmutUsr -> mutWtp matches wtpStartWrkr(). */
    int numWorkersNow;
    d_pthread_mutex_lock(&pThis->mutWtp);
    pthread_cleanup_push(mutexCancelCleanup, &pThis->mutWtp);
    numWorkersNow = wtpWrkrPublishTerminated(pWti);
    d_pthread_mutex_unlock(pThis->pmutUsr);

    pthread_cond_broadcast(&pThis->condThrdTrm); /* activate anyone waiting on thread shutdown */
    pthread_cleanup_pop(1); /* unlock mutex */
    /* Log only after both mutexes are released, as before WAIT_JOIN became
     * guarded by pmutUsr: keep the exit path free of logging under locks. */
    wtpWrkrLogTerminated(pWti, numWorkersNow);
    if (dbgTimeoutToStderr) {
        fprintf(stderr, "rsyslog debug: %p: worker exiting\n", pWti);
    }
    pthread_exit(0);
    return NULL; /* To suppress warning */
}
PRAGMA_DIAGNOSTIC_POP

/* start a new worker */
static rsRetVal ATTR_NONNULL() wtpStartWrkr(wtp_t *const pThis, const int permit_during_shutdown) {
    wti_t *pWti;
    int i;
    int iState;
    DEFiRet;

    ISOBJ_TYPE_assert(pThis, wtp);

    // TESTBENCH bughunt - remove when done! 2018-11-05 rgerhards
    if (dbgTimeoutToStderr) {
        fprintf(stderr, "%s: worker start requested, num workers currently %d\n", wtpGetDbgHdr(pThis),
                ATOMIC_LOAD_32BIT_RELAXED(&pThis->iCurNumWrkThrd, &pThis->mutCurNumWrkThrd));
    }

    d_pthread_mutex_lock(&pThis->mutWtp);

    /* Check state under mutex to prevent TOCTOU race where worker could be
     * created during shutdown. Must hold mutWtp to ensure state doesn't change
     * between check and worker creation.
     *
     * Note: An atomic read is required as wtpState is protected by its own
     * lock (mutWtpState). This lock on mutWtp ensures the check and
     * subsequent worker creation are an atomic unit, fixing the TOCTOU race.
     */
    const wtpState_t wtpState = (wtpState_t)ATOMIC_LOAD_32BIT((int *)&pThis->wtpState, &pThis->mutWtpState);
    if (wtpState != wtpState_RUNNING && !permit_during_shutdown) {
        d_pthread_mutex_unlock(&pThis->mutWtp);
        DBGPRINTF("%s: worker start requested during shutdown - ignored\n", wtpGetDbgHdr(pThis));
        if (dbgTimeoutToStderr) {
            fprintf(stderr, "rsyslog debug: %s: worker start requested during shutdown - ignored\n",
                    wtpGetDbgHdr(pThis));
        }
        return RS_RET_ERR; /* exceptional case, but really makes sense here! */
    }

    wtpJoinTerminatedWrkr(pThis);
    /* find free spot in thread table. */
    for (i = 0; i < pThis->iNumWorkerThreads; ++i) {
        if (wtiCASState(pThis->pWrkr[i], WRKTHRD_STOPPED, WRKTHRD_INITIALIZING) == RS_RET_OK) {
            break;
        }
    }

    if (i == pThis->iNumWorkerThreads) ABORT_FINALIZE(RS_RET_NO_MORE_THREADS);

    const sbool first_worker_runs_forever =
        i == 0 && (!pThis->bAllowFirstWorkerToTimeout || pThis->toFirstWrkShutdown == -1 ||
                   (pThis->toFirstWrkShutdown == -2 && pThis->toWrkShutdown == -1));
    if (first_worker_runs_forever || (i != 0 && pThis->toWrkShutdown == -1)) {
        wtiSetAlwaysRunning(pThis->pWrkr[i]);
    }

    pWti = pThis->pWrkr[i];
    /* The caller holds pmutUsr. A reused slot may still carry the marker from
     * its previous normal exit until it is started again. */
    wtiClearExiting(pWti);
    iState = pthread_create(&(pWti->thrdID), &pThis->attrThrd, wtpWorker, (void *)pWti);
    if (iState != 0) {
        wtiSetState(pWti, WRKTHRD_STOPPED);
        LogError(iState, RS_RET_ERR, "%s: pthread_create failed while starting a worker", wtpGetDbgHdr(pThis));
        ABORT_FINALIZE(RS_RET_ERR);
    }
    ATOMIC_INC(&pThis->iCurNumWrkThrd, &pThis->mutCurNumWrkThrd); /* we got one more! */

    // TESTBENCH bughunt - remove when done! 2018-11-05 rgerhards
    if (dbgTimeoutToStderr) {
        fprintf(stderr, "%s: wrkr start initiated with state %d, num workers now %d\n", wtpGetDbgHdr(pThis), iState,
                ATOMIC_LOAD_32BIT_RELAXED(&pThis->iCurNumWrkThrd, &pThis->mutCurNumWrkThrd));
    }
    DBGPRINTF("%s: started with state %d, num workers now %d\n", wtpGetDbgHdr(pThis), iState,
              ATOMIC_LOAD_32BIT_RELAXED(&pThis->iCurNumWrkThrd, &pThis->mutCurNumWrkThrd));

    /* wait for the new thread to initialize its signal mask and
     * cancellation cleanup handler before proceeding
     */
    do {
        d_pthread_cond_wait(&pThis->condThrdInitDone, &pThis->mutWtp);
    } while ((iState = wtiGetState(pWti)) == WRKTHRD_INITIALIZING);
    DBGPRINTF("%s: new worker finished initialization with state %d, num workers now %d\n", wtpGetDbgHdr(pThis), iState,
              ATOMIC_LOAD_32BIT_RELAXED(&pThis->iCurNumWrkThrd, &pThis->mutCurNumWrkThrd));
    // TESTBENCH bughunt - remove when done! 2018-11-05 rgerhards
    if (dbgTimeoutToStderr) {
        fprintf(stderr, "rsyslog debug: %s: started with state %d, num workers now %d\n", wtpGetDbgHdr(pThis), iState,
                ATOMIC_LOAD_32BIT_RELAXED(&pThis->iCurNumWrkThrd, &pThis->mutCurNumWrkThrd));
    }

finalize_it:
    d_pthread_mutex_unlock(&pThis->mutWtp);
    RETiRet;
}


/* set the number of worker threads that should be running. If less than currently running,
 * a new worker may be started. Please note that there is no guarantee the number of workers
 * said will be running after we exit this function. It is just a hint. If the number is
 * higher than one, and no worker is started, the "busy" condition is signaled to awake a worker.
 * So the caller can assume that there is at least one worker re-checking if there is "work to do"
 * after this function call.
 * Parameter "permit_during_shutdown" if true, permits worker starts while the system is
 * in shutdown state. The prime use case for this is persisting disk queues in enqueue only
 * mode, which is activated during shutdown.
 */
rsRetVal ATTR_NONNULL() wtpAdviseMaxWorkers(wtp_t *const pThis, int nMaxWrkr, const int permit_during_shutdown) {
    DEFiRet;
    int nMissing; /* number workers missing to run */
    int nWakeups;
    int nStartable;
    int i;

    ISOBJ_TYPE_assert(pThis, wtp);

    if (nMaxWrkr == 0) FINALIZE;

    if (nMaxWrkr > pThis->iNumWorkerThreads) /* limit to configured maximum */
        nMaxWrkr = pThis->iNumWorkerThreads;

    const int curNumWrkThrd = ATOMIC_LOAD_32BIT(&pThis->iCurNumWrkThrd, &pThis->mutCurNumWrkThrd);
    nMissing = wtiGetWorkerStartBudget(pThis->pWrkr, pThis->iNumWorkerThreads, nMaxWrkr);

    if (nMissing > 0) {
        if (curNumWrkThrd > 0) {
            LogMsg(0, RS_RET_OPERATION_STATUS, LOG_INFO,
                   "%s: high activity - starting %d additional worker thread(s), "
                   "currently %d active worker threads.",
                   wtpGetDbgHdr(pThis), nMissing, curNumWrkThrd);
        }
        /* Start only actually free slots. Exiting slots remain owned by their
         * terminating threads; the persistent first worker remains available
         * in regular classic queue pools. A start failure still falls through
         * to the useful waiter-wakeup pass below.
         */
        nStartable = 0;
        for (i = 0; i < pThis->iNumWorkerThreads; ++i) {
            const int workerState = wtiGetState(pThis->pWrkr[i]);
            if (workerState == WRKTHRD_STOPPED || workerState == WRKTHRD_WAIT_JOIN) ++nStartable;
        }
        if (nStartable > nMissing) nStartable = nMissing;
        for (i = 0; i < nStartable; ++i) {
            const rsRetVal startRet = wtpStartWrkr(pThis, permit_during_shutdown);
            if (startRet != RS_RET_OK && iRet == RS_RET_OK) iRet = startRet;
        }
        /* A slot that has left its queue loop but not yet reached WAIT_JOIN
         * is not startable, and as an exiting worker it is not wakeable
         * either. If it is the only slot (e.g. the single DA transfer worker
         * retiring at low water), dropping the advice here stalls producers
         * until their enqueue timeout. Hand the remaining starts to such
         * slots instead; wtpWorker() resumes them before publishing WAIT_JOIN.
         */
        int nRestart = nMissing - nStartable;
        const wtpState_t wtpState = (wtpState_t)ATOMIC_LOAD_32BIT((int *)&pThis->wtpState, &pThis->mutWtpState);
        if (wtpState != wtpState_RUNNING && !permit_during_shutdown) nRestart = 0;
        for (i = 0; i < pThis->iNumWorkerThreads && nRestart > 0; ++i) {
            if (wtiRequestRestart(pThis->pWrkr[i])) {
                DBGPRINTF("%s: start advice handed to exiting worker %d\n", wtpGetDbgHdr(pThis), i);
                --nRestart;
            }
        }
    }

    /* The queue mutex is held by qqueueAdviseMaxWorkers(). Re-evaluate after
     * each synchronous worker start: initialized workers consume budget, while
     * existing waiters still need individual signals for the remaining slots.
     */
    nWakeups = wtiGetWakeupBudget(pThis->pWrkr, pThis->iNumWorkerThreads, nMaxWrkr);
    for (i = 0; i < pThis->iNumWorkerThreads && nWakeups > 0; ++i) {
        if (wtiReserveWakeup(pThis->pWrkr[i])) {
            pthread_cond_signal(&pThis->pWrkr[i]->pcondBusy);
            --nWakeups;
        }
    }

finalize_it:
    RETiRet;
}


rsRetVal wtpWakeupAllWrkr(wtp_t *pThis) {
    if (pThis == NULL) return RS_RET_PARAM_ERROR;
    if (!pThis->workers_ready) return RS_RET_OK;
    /* The caller holds pmutUsr, which is the mutex associated with pcondBusy.
     * Do not use mutWtp here: it cannot serialize condition predicates. */
    for (int i = 0; i < pThis->iNumWorkerThreads; ++i) {
        if (wtiGetState(pThis->pWrkr[i]) != WRKTHRD_STOPPED) pthread_cond_signal(&pThis->pWrkr[i]->pcondBusy);
    }
    return RS_RET_OK;
}


/* some simple object access methods
 * Note: the semicolons behind the macros are actually empty declarations. This is
 * a work-around for clang-format's missing understanding of generative macros.
 * Some compilers may flag this empty declarations by a warning. If so, we need
 * to disable this warning. Alternatively, we could exclude this code from being
 * reformatted by clang-format;
 */
DEFpropSetMeth(wtp, toWrkShutdown, long);
DEFpropSetMeth(wtp, toFirstWrkShutdown, long);
DEFpropSetMeth(wtp, wtpState, wtpState_t);
DEFpropSetMeth(wtp, iNumWorkerThreads, int);
DEFpropSetMeth(wtp, pUsr, void *);
DEFpropSetMethPTR(wtp, pmutUsr, pthread_mutex_t);
DEFpropSetMethFP(wtp, pfChkStopWrkr, rsRetVal (*pVal)(void *, int));
DEFpropSetMethFP(wtp, pfRateLimiter, rsRetVal (*pVal)(void *));
DEFpropSetMethFP(wtp, pfGetDeqBatchSize, rsRetVal (*pVal)(void *, int *));
DEFpropSetMethFP(wtp, pfDoWork, rsRetVal (*pVal)(void *, void *));
DEFpropSetMethFP(wtp, pfObjProcessed, rsRetVal (*pVal)(void *, wti_t *));
DEFpropSetMethFP(wtp, pfIdleTimeout, rsRetVal (*pVal)(void *));
DEFpropSetMeth(wtp, bAllowFirstWorkerToTimeout, sbool);


/* set the debug header message
 * The passed-in string is duplicated. So if the caller does not need
 * it any longer, it must free it. Must be called only before object is finalized.
 * rgerhards, 2008-01-09
 */
rsRetVal wtpSetDbgHdr(wtp_t *pThis, uchar *pszMsg, size_t lenMsg) {
    DEFiRet;

    ISOBJ_TYPE_assert(pThis, wtp);
    assert(pszMsg != NULL);

    if (lenMsg < 1) ABORT_FINALIZE(RS_RET_PARAM_ERROR);

    if (pThis->pszDbgHdr != NULL) {
        free(pThis->pszDbgHdr);
        pThis->pszDbgHdr = NULL;
    }

    if ((pThis->pszDbgHdr = malloc(lenMsg + 1)) == NULL) ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);

    memcpy(pThis->pszDbgHdr, pszMsg, lenMsg + 1); /* always think about the \0! */

finalize_it:
    RETiRet;
}

/* dummy */
static rsRetVal wtpQueryInterface(interface_t __attribute__((unused)) * i) {
    return RS_RET_NOT_IMPLEMENTED;
}

/* exit our class
 */
BEGINObjClassExit(wtp, OBJ_IS_CORE_MODULE) /* CHANGE class also in END MACRO! */
    CODESTARTObjClassExit(wtp);
    /* release objects we no longer need */
    objRelease(glbl, CORE_COMPONENT);
ENDObjClassExit(wtp)


/* Initialize the stream class. Must be called as the very first method
 * before anything else is called inside this class.
 * rgerhards, 2008-01-09
 */
BEGINObjClassInit(wtp, 1, OBJ_IS_CORE_MODULE)
    /* request objects we use */
    CHKiRet(objUse(glbl, CORE_COMPONENT));
ENDObjClassInit(wtp)
