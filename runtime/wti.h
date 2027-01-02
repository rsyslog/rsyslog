/* SPDX-License-Identifier: Apache-2.0 */

/* Definition of the worker thread instance (wti) class.
 *
 * Copyright 2008-2017 Adiscon GmbH.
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

#ifndef WTI_H_INCLUDED
#define WTI_H_INCLUDED

#include <pthread.h>
#include <stdlib.h>
#include "wtp.h"
#include "obj.h"
#include "batch.h"
#include "action.h"

struct rscript_var_cache;
struct queue_s;

enum { WTI_CALLBACK_UNKNOWN, WTI_CALLBACK_SUCCEEDED, WTI_CALLBACK_FAILED };


#define ACT_STATE_RDY 0 /* action ready, waiting for new transaction */
#define ACT_STATE_ITX 1 /* transaction active, waiting for new data or commit */
/* 2 currently not being used */
#define ACT_STATE_RTRY 3 /* failure occurred, trying to restablish ready state */
#define ACT_STATE_SUSP 4 /* suspended due to failure (return fail until timeout expired) */
#define ACT_STATE_DATAFAIL                                            \
    5 /* suspended due to failure in data, which means the message in \
questions needs to be dropped as it will always fail. The             \
action must still do a "normal" retry in order to bring               \
it back to regular state. */
#define ACT_STATE_DISABLED                                  \
    6 /* action encountered an unrecoverable failure and is \
         permanently disabled for this process lifetime */
/* note: 3 bit bit field --> highest value is 7! */

typedef struct actWrkrInfo {
    action_t *pAction;
    void *actWrkrData;
    uint16_t uResumeOKinRow; /* number of times in a row that resume said OK with an
                    immediate failure following */
    int iNbrResRtry; /* number of retries since last suspend */
    sbool bHadAutoCommit; /* did an auto-commit happen during doAction()? */
    struct {
        unsigned actState : 3;
    } flags;
    union {
        struct {
            actWrkrIParams_t *iparams; /* dynamically sized array for transactional outputs */
            int currIParam;
            int maxIParams; /* current max */
        } tx;
        struct {
            actWrkrIParams_t actParams[CONF_OMOD_NUMSTRINGS_MAXSIZE];
        } nontx;
    } p; /* short name for "parameters" */
} actWrkrInfo_t;

/* the worker thread instance class */
struct wti_s {
    BEGINobjInstance
        ;
        pthread_t thrdID; /* thread ID */
        int bIsRunning; /* is this thread currently running? (must be int for atomic op!) */
        sbool bAlwaysRunning; /* should this thread always run? */
        int workerIndex; /* stable slot in the owning worker pool */
        int *pbShutdownImmediate; /* end processing of this batch immediately if set to 1 */
        DEF_ATOMIC_HELPER_MUT(*pmutShutdownImmediate); /* fallback mutex for atomic access */
        wtp_t *pWtp; /* my worker thread pool (important if only the work thread instance is passed! */
        /* Worker-private outcome of the current outer queue callback. Reset
         * before cancellation is enabled; nested Direct commit failures may
         * set FAILED. Only SUCCEEDED proves that existing COMM entries need
         * no replay after a later slowdown or shutdown cancellation. Cleanup
         * reads this on the same thread, or maintenance only after join. */
        uint8_t callback_outcome;
        batch_t batch; /* pointer to an object array meaningful for current user
                  pointer (e.g. queue pUsr data elemt) */
        /* Queue batch source and its logical owner. Both are protected by
         * the source mutex (home mutex for ordinary workers) and are NULL
         * while no responsibility is live. Local helpers change source only
         * with cancellation disabled and exclusive ownership of this WTI;
         * shutdown maintenance waits for join before accessing its lease. */
        struct queue_s *source_queue;
        struct queue_s *logical_owner;
        uchar *pszDbgHdr; /* header string for debug messages */
        actWrkrInfo_t *actWrkrInfo; /* *array* of action wrkr infos for all actions
                          (sized for max nbr of actions in config!) */
        int n_act_wrkr_info; /* number of entries actWrkrInfo was allocated with */
        /* config gate slot (reload-gate.c); NULL unless this worker ran the
         * gated consumer used with config.reloadOnHUP="on" */
        struct reloadGateSlot_s *gateSlot;
        pthread_cond_t pcondBusy; /* condition to wake up the worker, protected by pmutUsr in wtp */
        /* Queue-local deferred batch cleanup is bounded by batch.maxElem. */
        smsg_t **p_deferred_msgs;
        int n_deferred_msgs;
        /* Both fields are protected by pWtp->pmutUsr, the queue mutex used
         * with pcondBusy. A producer reserves a registered waiter before it
         * signals, preventing one enqueue from being spent on a running slot.
         */
        uint8_t bWaitingForWork;
        uint8_t bWakeupReserved;
        /* Set immediately before wtiWorker leaves its queue loop. The thread
         * may still release action-worker state afterwards, but it must no
         * longer be budgeted as a queue consumer. It is atomic because cancel
         * cleanup may race a producer holding pmutUsr.
         */
        int bExiting;
        /* Protected by pWtp->pmutUsr. Worker-start advice that finds no free
         * slot may hand its start to a slot that is exiting but has not yet
         * reached WAIT_JOIN: that slot can be neither started nor signalled.
         * wtpWorker() consumes the request under pmutUsr before it publishes
         * WAIT_JOIN and then resumes queue processing instead of exiting.
         */
        uint8_t bRestartRequested;
        DEF_ATOMIC_HELPER_MUT(mutIsRunning);
        struct {
            uint8_t script_errno; /* errno-type interface for RainerScript functions */
            uint8_t bPrevWasSuspended;
            uint8_t bDoAutoCommit; /* do a commit after each message
                                    * this is usually set for batches with 0 element, but may
                                    * also be added as a user-selectable option (not implemented yet)
                                    */
            uint16_t rulesetCallDepth; /* synchronous ruleset call nesting depth */
            struct rscript_var_cache *var_cache; /* selector-local RainerScript snapshots */
        } execState; /* state for the execution engine */
};


static inline int wtiIsShutdownImmediate(const wti_t *const pWti) {
#ifdef HAVE_ATOMIC_BUILTINS
    return ATOMIC_LOAD_32BIT(pWti->pbShutdownImmediate, NULL);
#else
    return ATOMIC_LOAD_32BIT(pWti->pbShutdownImmediate, pWti->pmutShutdownImmediate);
#endif
}

/* The caller must hold pWti->pWtp->pmutUsr. */
static inline int ATTR_NONNULL(1) wtiReserveWakeup(wti_t *const pWti) {
    if (ATOMIC_LOAD_32BIT(&pWti->bExiting, &pWti->mutIsRunning) || !pWti->bWaitingForWork || pWti->bWakeupReserved)
        return 0;
    pWti->bWakeupReserved = 1;
    return 1;
}

/* The caller must hold pWti->pWtp->pmutUsr. An exiting slot that already
 * holds a restart request re-enters its queue loop and re-checks for work
 * without a signal, so it is live capacity like a freshly started worker.
 */
static inline int ATTR_NONNULL(1) wtiWillConsume(wti_t *const pWti) {
    return !ATOMIC_LOAD_32BIT(&pWti->bExiting, &pWti->mutIsRunning) || pWti->bRestartRequested;
}

/* The caller must hold every worker's pWtp->pmutUsr. A worker that is
 * executing queue work counts toward the requested parallelism. A registered
 * waiter counts only after a producer has reserved its signal: until then it
 * cannot make progress on the current enqueue. WAIT_JOIN is deliberately not
 * counted, because it can no longer consume queue work even before its slot
 * is reset to STOPPED.
 */
static inline int ATTR_NONNULL(1) wtiCountsTowardWorkerBudget(wti_t *const pWti) {
    const int state = ATOMIC_LOAD_32BIT(&pWti->bIsRunning, &pWti->mutIsRunning);

    return state == WRKTHRD_RUNNING && wtiWillConsume(pWti) && (!pWti->bWaitingForWork || pWti->bWakeupReserved);
}

/* The caller must hold every worker's pWtp->pmutUsr. A registered waiter is
 * live capacity because it can be signalled; an exiting worker is not, even
 * though its thread has not yet reached WAIT_JOIN.
 */
static inline int ATTR_NONNULL(1) wtiCountsTowardWorkerStartBudget(wti_t *const pWti) {
    const int state = ATOMIC_LOAD_32BIT(&pWti->bIsRunning, &pWti->mutIsRunning);

    return wtiWillConsume(pWti) && (state == WRKTHRD_INITIALIZING || state == WRKTHRD_RUNNING);
}

/* The caller must hold every worker's pWtp->pmutUsr. */
static inline int ATTR_NONNULL(1)
    wtiGetWorkerStartBudget(wti_t *const *const ppWti, const int nWorkers, const int nMaxWrkr) {
    int i;
    int nLive = 0;

    for (i = 0; i < nWorkers; ++i) {
        if (wtiCountsTowardWorkerStartBudget(ppWti[i])) ++nLive;
    }

    return nLive < nMaxWrkr ? nMaxWrkr - nLive : 0;
}

/* The caller must hold every worker's pWtp->pmutUsr. */
static inline int ATTR_NONNULL(1)
    wtiGetWakeupBudget(wti_t *const *const ppWti, const int nWorkers, const int nMaxWrkr) {
    int i;
    int nAvailable = 0;

    for (i = 0; i < nWorkers; ++i) {
        if (wtiCountsTowardWorkerBudget(ppWti[i])) ++nAvailable;
    }

    return nAvailable < nMaxWrkr ? nMaxWrkr - nAvailable : 0;
}

/* The caller must hold pWti->pWtp->pmutUsr. */
static inline void ATTR_NONNULL(1) wtiClearWaitReservation(wti_t *const pWti) {
    pWti->bWaitingForWork = 0;
    pWti->bWakeupReserved = 0;
}

/* The caller must hold pWti->pWtp->pmutUsr. */
static inline void ATTR_NONNULL(1) wtiMarkExiting(wti_t *const pWti) {
    ATOMIC_STORE_32BIT(&pWti->bExiting, &pWti->mutIsRunning, 1);
}

/* The caller must hold pWti->pWtp->pmutUsr. */
static inline void ATTR_NONNULL(1) wtiClearExiting(wti_t *const pWti) {
    ATOMIC_STORE_32BIT(&pWti->bExiting, &pWti->mutIsRunning, 0);
    pWti->bRestartRequested = 0;
}

/* The caller must hold pWti->pWtp->pmutUsr. Hand one worker start to a slot
 * that has left its queue loop but is still RUNNING. Such a slot is neither
 * startable (only STOPPED/WAIT_JOIN are) nor wakeable (exiting workers do
 * not wait on pcondBusy); without this hand-off the start advice is lost.
 * Returns 1 if the slot accepted the request.
 */
static inline int ATTR_NONNULL(1) wtiRequestRestart(wti_t *const pWti) {
    if (pWti->bRestartRequested || !ATOMIC_LOAD_32BIT(&pWti->bExiting, &pWti->mutIsRunning) ||
        ATOMIC_LOAD_32BIT(&pWti->bIsRunning, &pWti->mutIsRunning) != WRKTHRD_RUNNING)
        return 0;
    pWti->bRestartRequested = 1;
    return 1;
}

/* The caller must hold pWti->pWtp->pmutUsr. Called by the exiting thread
 * itself before it publishes WAIT_JOIN. Returns 1 if the worker must resume
 * its queue loop; the exiting mark is then withdrawn as on a fresh start.
 */
static inline int ATTR_NONNULL(1) wtiConsumeRestartRequest(wti_t *const pWti) {
    if (!pWti->bRestartRequested) return 0;
    wtiClearExiting(pWti);
    return 1;
}

/* prototypes */
rsRetVal wtiConstruct(wti_t **ppThis);
rsRetVal wtiConstructFinalize(wti_t *const pThis);
/* grow actWrkrInfo to at least nEntries (zeroed tail); only the owning
 * thread, and only while no action number >= the old size can be in use
 * by it (config gate, reload-gate.c) */
rsRetVal wtiGrowActWrkrInfo(wti_t *const pThis, const int nEntries);
rsRetVal wtiDestruct(wti_t **ppThis);
rsRetVal wtiWorker(wti_t *const pThis);
rsRetVal wtiSetDbgHdr(wti_t *const pThis, uchar *pszMsg, size_t lenMsg);
uchar *ATTR_NONNULL() wtiGetDbgHdr(const wti_t *const pThis);
rsRetVal wtiCancelThrd(wti_t *const pThis, const uchar *const cancelobj);
void ATTR_NONNULL() wtiJoinThrd(wti_t *const pThis);
rsRetVal wtiSetAlwaysRunning(wti_t *const pThis);
rsRetVal wtiSetState(wti_t *const pThis, int bNew);
rsRetVal wtiCASState(wti_t *const pThis, const int oldVal, const int newVal);
rsRetVal wtiWakeupThrd(wti_t *const pThis);
int wtiGetState(wti_t *const pThis);
wti_t *wtiGetDummy(void);
int ATTR_NONNULL() wtiWaitNonEmpty(wti_t *const pThis, const struct timespec timeout);
PROTOTYPEObjClassInit(wti);
PROTOTYPEObjClassExit(wti);
PROTOTYPEpropSetMeth(wti, pszDbgHdr, uchar *);
PROTOTYPEpropSetMeth(wti, pWtp, wtp_t *);

#define getActionStateByNbr(pWti, iActNbr) ((uint8_t)((pWti)->actWrkrInfo[(iActNbr)].flags.actState))
#define getActionState(pWti, pAction) (((uint8_t)(pWti)->actWrkrInfo[(pAction)->iActionNbr].flags.actState))
#define setActionState(pWti, pAction, newState) ((pWti)->actWrkrInfo[(pAction)->iActionNbr].flags.actState = (newState))
#define getActionResumeInRow(pWti, pAction) (((pWti)->actWrkrInfo[(pAction)->iActionNbr].uResumeOKinRow))
#define setActionResumeInRow(pWti, pAction, val) ((pWti)->actWrkrInfo[(pAction)->iActionNbr].uResumeOKinRow = (val))
#define incActionResumeInRow(pWti, pAction) ((pWti)->actWrkrInfo[(pAction)->iActionNbr].uResumeOKinRow++)
#define getActionNbrResRtry(pWti, pAction) (((pWti)->actWrkrInfo[(pAction)->iActionNbr].iNbrResRtry))
#define setActionNbrResRtry(pWti, pAction, val) ((pWti)->actWrkrInfo[(pAction)->iActionNbr].iNbrResRtry = (val))
#define incActionNbrResRtry(pWti, pAction) ((pWti)->actWrkrInfo[(pAction)->iActionNbr].iNbrResRtry++)
#define wtiInitIParam(piparams) (memset((piparams), 0, sizeof(actWrkrIParams_t)))

#define wtiGetScriptErrno(pWti) ((pWti)->execState.script_errno)
#define wtiSetScriptErrno(pWti, newval) (pWti)->execState.script_errno = (newval)

static inline uint8_t ATTR_UNUSED ATTR_NONNULL(1) wtiGetPrevWasSuspended(const wti_t *const pWti) {
    assert(pWti != NULL);
    return pWti->execState.bPrevWasSuspended;
}

static inline void __attribute__((unused)) wtiResetExecState(wti_t *const pWti, batch_t *const pBatch) {
    wtiSetScriptErrno(pWti, 0);
    pWti->execState.bPrevWasSuspended = 0;
    pWti->execState.bDoAutoCommit = (batchNumMsgs(pBatch) == 1);
    pWti->execState.rulesetCallDepth = 0;
    pWti->execState.var_cache = NULL;
}


rsRetVal wtiNewIParam(wti_t *const pWti, action_t *const pAction, actWrkrIParams_t **piparams);
#endif /* #ifndef WTI_H_INCLUDED */
