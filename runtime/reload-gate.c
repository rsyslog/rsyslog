/* SPDX-License-Identifier: Apache-2.0 */

/**
 * @file reload-gate.c
 * @brief Per-batch config gate for global(config.reloadOnHUP="on").
 *
 * See reload-gate.h for the purpose. This file holds the state and the
 * protocol.
 *
 * Concurrency & Locking
 * ---------------------
 * - gateWord: bit 0 = reload pending, upper bits = config epoch. Written
 *   only by the reloader while it holds reloaderMut, read by every worker
 *   once per batch.
 * - Each worker has its own slot (reloadGateSlot_t), reached through its
 *   wti_t. `inside` counts the threads inside through that slot: 0 or 1
 *   for an own slot, any number for fallbackSlot. It is changed only by
 *   the entering/leaving threads and read by the reloader; `epoch` is
 *   private to the owning thread.
 * - fallbackSlot is shared by threads whose own slot could not be
 *   allocated (out of memory). They follow the same protocol through it,
 *   so the gate stays correct without a registry entry.
 * - tlsEntered/tlsDepth (thread-local) hold the slot a thread entered
 *   through and its nesting depth. Nesting is tracked per thread, not per
 *   wti_t: a worker that reaches a direct-mode ruleset queue runs it with
 *   the thread's dummy wti_t, and that nested entry must not park while
 *   the outer slot is inside.
 * - actCapacity: number of action numbers a worker table must cover (high
 *   water of all configs, 0 unless config.reloadOnHUP="on"). It is raised
 *   only while the gate is held (reloadGateReserveActionNbrs()), so a
 *   worker inside the gate never sees it change. Each thread grows its own
 *   table on gate entry, in the same protocol step where it checks the
 *   epoch; a thread that cannot grow its table leaves the gate again and
 *   retries, so it never runs a batch against actions its table lacks.
 * - The slot list (registry) is protected by regMut. A worker adds its slot
 *   on its first batch; wtiDestruct removes it. The reloader scans the list
 *   under regMut.
 * - parkMut/parkCond: used only by workers that found a reload pending and
 *   by the reloader when it clears the pending bit.
 * - reloaderMut serializes reloaders (main thread HUP handling and the
 *   imdiag test command).
 *
 * Correctness of the handshake: a worker stores inside=1 and then loads
 * gateWord; the reloader stores pending and then loads every inside flag.
 * Both pairs are sequentially consistent, so at least one side sees the
 * other: the worker is either seen inside (and the reloader waits) or sees
 * pending (and parks before running any ruleset code).
 *
 * Without atomic builtins the same protocol runs with regMut held around
 * the worker's store and load, which is slower but equally correct.
 *
 * Copyright 2026 Rainer Gerhards and Adiscon GmbH.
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

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "rsyslog.h"
#include "wti.h"
#include "rsconf.h"
#include "ruleset.h"
#include "linkedlist.h"
#include "srUtils.h"
#include "reload-gate.h"
#include "../grammar/rainerscript.h"

struct reloadGateSlot_s {
    int inside; /* number of threads inside through this slot */
    wti_t *pWti; /* owner (own slots only); read by the reloader only while the gate is held */
    unsigned epoch; /* last epoch the owning thread saw */
    struct reloadGateSlot_s *prev;
    struct reloadGateSlot_s *next;
};
typedef struct reloadGateSlot_s reloadGateSlot_t;

#define GATE_PENDING 1u

static unsigned gateWord = 0;
static pthread_mutex_t regMut = PTHREAD_MUTEX_INITIALIZER;
static reloadGateSlot_t *slotList = NULL;
static pthread_mutex_t parkMut = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t parkCond = PTHREAD_COND_INITIALIZER;
static pthread_mutex_t reloaderMut = PTHREAD_MUTEX_INITIALIZER;
static reloadGateSlot_t fallbackSlot; /* shared, never on slotList */
static int actCapacity = 0;
static __thread reloadGateSlot_t *tlsEntered = NULL;
static __thread int tlsDepth = 0;

/* ---------- primitive accesses ---------- */

#ifdef HAVE_ATOMIC_BUILTINS
static inline unsigned loadGateWord(void) {
    return __atomic_load_n(&gateWord, __ATOMIC_SEQ_CST);
}
static inline void storeGateWord(const unsigned v) {
    __atomic_store_n(&gateWord, v, __ATOMIC_SEQ_CST);
}
static inline void leaveInside(reloadGateSlot_t *const s) {
    __atomic_sub_fetch(&s->inside, 1, __ATOMIC_SEQ_CST);
}
static inline int loadCapacity(void) {
    return __atomic_load_n(&actCapacity, __ATOMIC_SEQ_CST);
}
static inline void storeCapacity(const int v) {
    __atomic_store_n(&actCapacity, v, __ATOMIC_SEQ_CST);
}
static inline int loadInside(reloadGateSlot_t *const s) {
    return __atomic_load_n(&s->inside, __ATOMIC_SEQ_CST);
}
/* count this thread inside, then read the gate word; seq_cst on both */
static inline unsigned enterHandshake(reloadGateSlot_t *const s) {
    __atomic_add_fetch(&s->inside, 1, __ATOMIC_SEQ_CST);
    return loadGateWord();
}
#else
/* Without builtins every access to the shared words is done under regMut. */
static inline unsigned loadGateWord(void) {
    unsigned v;
    pthread_mutex_lock(&regMut);
    v = gateWord;
    pthread_mutex_unlock(&regMut);
    return v;
}
static inline void storeGateWord(const unsigned v) {
    pthread_mutex_lock(&regMut);
    gateWord = v;
    pthread_mutex_unlock(&regMut);
}
static inline void leaveInside(reloadGateSlot_t *const s) {
    pthread_mutex_lock(&regMut);
    --s->inside;
    pthread_mutex_unlock(&regMut);
}
static inline int loadCapacity(void) {
    int v;
    pthread_mutex_lock(&regMut);
    v = actCapacity;
    pthread_mutex_unlock(&regMut);
    return v;
}
static inline void storeCapacity(const int v) {
    pthread_mutex_lock(&regMut);
    actCapacity = v;
    pthread_mutex_unlock(&regMut);
}
/* called with regMut held (scan) */
static inline int loadInside(reloadGateSlot_t *const s) {
    return s->inside;
}
static inline unsigned enterHandshake(reloadGateSlot_t *const s) {
    unsigned v;
    pthread_mutex_lock(&regMut);
    ++s->inside;
    v = gateWord;
    pthread_mutex_unlock(&regMut);
    return v;
}
#endif

/* ---------- helpers ---------- */

static long long monoMs(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void sleepMs(const int ms) {
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    while (nanosleep(&ts, &ts) == -1 && errno == EINTR) {
    }
}

/* ---------- worker side ---------- */

/* First entry of a worker: allocate and register its slot. On out of
 * memory the thread uses the shared fallbackSlot for this entry (and
 * tries again next time); the protocol is the same, so it stays gated. */
static reloadGateSlot_t *registerSlot(wti_t *const pWti) {
    reloadGateSlot_t *const s = calloc(1, sizeof(*s));
    if (s == NULL) return &fallbackSlot;
    s->pWti = pWti;
    s->epoch = ~0u; /* first entry always checks the action table */
    pthread_mutex_lock(&regMut);
    s->next = slotList;
    if (slotList != NULL) slotList->prev = s;
    slotList = s;
    pthread_mutex_unlock(&regMut);
    pWti->gateSlot = s;
    return s;
}

static void park(void) {
    int oldState;
    pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, &oldState);
    pthread_mutex_lock(&parkMut);
    while (loadGateWord() & GATE_PENDING) {
        pthread_cond_wait(&parkCond, &parkMut);
    }
    pthread_mutex_unlock(&parkMut);
    pthread_setcancelstate(oldState, NULL);
}

/* Make pWti's action table cover actCapacity. Called inside the gate, so
 * actCapacity cannot change meanwhile. Returns 0 on out of memory. */
static int failGrows = 0; /* test support: fail this many grows; regMut */

static int tableFits(wti_t *const pWti) {
    const int need = loadCapacity();
    int inject;
    if (pWti->n_act_wrkr_info >= need) return 1;
    pthread_mutex_lock(&regMut);
    inject = failGrows > 0;
    if (inject) --failGrows;
    pthread_mutex_unlock(&regMut);
    if (inject) return 0;
    return wtiGrowActWrkrInfo(pWti, need) == RS_RET_OK;
}

/* out of memory while growing: report once per process, then wait outside */
static int growFailReported = 0; /* protected by regMut */
static void tableGrowFailed(void) {
    int report;
    pthread_mutex_lock(&regMut);
    report = !growFailReported;
    growFailReported = 1;
    pthread_mutex_unlock(&regMut);
    if (report) {
        LogError(0, RS_RET_OUT_OF_MEMORY,
                 "config gate: out of memory while growing a worker action table; "
                 "the worker waits and retries");
    }
    sleepMs(100); /* cancellation point, the thread is outside the gate */
}

void reloadGateEnter(wti_t *const pWti) {
    reloadGateSlot_t *s;
    unsigned word;

    if (tlsEntered != NULL) { /* nested entry on the same thread: never park */
        /* The thread is inside through its outer slot, so no reload can
         * commit until it leaves; waiting here only delays that reload. */
        while (!tableFits(pWti)) tableGrowFailed();
        ++tlsDepth;
        return;
    }
    s = pWti->gateSlot;
    if (s == NULL) s = registerSlot(pWti);
    for (;;) {
        word = enterHandshake(s);
        if (word & GATE_PENDING) {
            leaveInside(s);
            park();
            continue;
        }
        /* a new epoch (or the shared fallback slot) may mean new actions */
        if ((s == &fallbackSlot || s->epoch != (word >> 1)) && !tableFits(pWti)) {
            leaveInside(s);
            tableGrowFailed();
            continue;
        }
        break;
    }
    if (s != &fallbackSlot) s->epoch = word >> 1;
    tlsDepth = 1;
    tlsEntered = s;
}

void reloadGateLeave(wti_t __attribute__((unused)) *const pWti) {
    reloadGateSlot_t *const s = tlsEntered;
    if (s == NULL) return; /* not entered (defensive) */
    if (--tlsDepth == 0) {
        tlsEntered = NULL;
        leaveInside(s);
    }
}

void reloadGateForget(wti_t *const pWti) {
    reloadGateSlot_t *const s = pWti->gateSlot;
    if (s == NULL) return;
    pthread_mutex_lock(&regMut);
    if (s->prev != NULL) s->prev->next = s->next;
    if (s->next != NULL) s->next->prev = s->prev;
    if (slotList == s) slotList = s->next;
    pthread_mutex_unlock(&regMut);
    free(s);
    pWti->gateSlot = NULL;
}

/* ---------- reloader side ---------- */

/* clear pending (and bump the epoch), then wake parked workers */
static void releaseLocked(const int bBumpEpoch) {
    unsigned word = loadGateWord();
    unsigned epoch = word >> 1;
    if (bBumpEpoch) ++epoch;
    pthread_mutex_lock(&parkMut);
    storeGateWord(epoch << 1);
    pthread_cond_broadcast(&parkCond);
    pthread_mutex_unlock(&parkMut);
}

/* 1 if every registered slot is outside, 0 otherwise */
static int allOutside(void) {
    int ok = 1;
    pthread_mutex_lock(&regMut);
    if (loadInside(&fallbackSlot)) ok = 0;
    for (reloadGateSlot_t *s = slotList; ok && s != NULL; s = s->next) {
        if (loadInside(s)) {
            ok = 0;
            break;
        }
    }
    pthread_mutex_unlock(&regMut);
    return ok;
}

/* The reloader thread must not be cancelled while the gate is pending or
 * held: parked workers would never be woken. Cancellation is disabled from
 * the start of reloadGateQuiesce() until the gate is released; the
 * previous state is kept here (protected by reloaderMut). Waiting is
 * bounded by the quiesce timeout. */
static int heldCancelState;

rsRetVal reloadGateQuiesce(const int timeoutMs, const int *const pbAbort) {
    DEFiRet;
    int oldCancel;

    pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, &oldCancel);
    pthread_mutex_lock(&reloaderMut);
    heldCancelState = oldCancel;
    storeGateWord(loadGateWord() | GATE_PENDING);
    const long long deadline = monoMs() + timeoutMs;
    for (;;) {
        if (allOutside()) FINALIZE; /* success: gate and reloaderMut stay held */
        if (pbAbort != NULL && *pbAbort) {
            iRet = RS_RET_TERMINATE_NOW;
            break;
        }
        if (monoMs() >= deadline) {
            iRet = RS_RET_TIMED_OUT;
            break;
        }
        sleepMs(1);
    }
    releaseLocked(0);
    pthread_mutex_unlock(&reloaderMut);
    pthread_setcancelstate(oldCancel, NULL);

finalize_it:
    RETiRet;
}

rsRetVal reloadGateQuiesceRetry(const int timeoutMs, const int retries, const int *const pbAbort) {
    rsRetVal iRet = RS_RET_TIMED_OUT;
    int pauseMs = 100;
    for (int attempt = 0; attempt <= retries; ++attempt) {
        iRet = reloadGateQuiesce(timeoutMs, pbAbort);
        if (iRet != RS_RET_TIMED_OUT) break;
        if (attempt < retries) {
            sleepMs(pauseMs);
            pauseMs *= 2;
        }
    }
    return iRet;
}

void reloadGateRelease(const int bBumpEpoch) {
    const int oldCancel = heldCancelState;
    releaseLocked(bBumpEpoch);
    pthread_mutex_unlock(&reloaderMut);
    pthread_setcancelstate(oldCancel, NULL);
}

unsigned reloadGateEpoch(void) {
    return loadGateWord() >> 1;
}

int reloadGateActionCapacity(void) {
    return loadCapacity();
}

void reloadGateNoteActionCount(const int nActions) {
    pthread_mutex_lock(&reloaderMut);
    if (nActions > loadCapacity()) storeCapacity(nActions);
    pthread_mutex_unlock(&reloaderMut);
}

int reloadGateReserveActionNbrs(const int count) {
    /* caller holds the gate (and thereby reloaderMut) */
    const int first = loadCapacity();
    storeCapacity(first + count);
    return first;
}

/* ---------- status (test support) ---------- */

rsRetVal reloadGateStatus(const int timeoutMs, char *const out, const size_t lenOut) {
    int nSlots = 0;
    int minTable = -1;
    int maxTable = -1;
    int capacity;
    DEFiRet;

    /* read other workers' tables only while every one of them is outside */
    CHKiRet(reloadGateQuiesce(timeoutMs, NULL));
    capacity = loadCapacity();
    pthread_mutex_lock(&regMut);
    for (reloadGateSlot_t *s = slotList; s != NULL; s = s->next) {
        const int n = s->pWti->n_act_wrkr_info;
        ++nSlots;
        if (minTable < 0 || n < minTable) minTable = n;
        if (n > maxTable) maxTable = n;
    }
    pthread_mutex_unlock(&regMut);
    reloadGateRelease(0);

finalize_it:
    if (out != NULL && lenOut > 0) {
        if (iRet == RS_RET_OK) {
            snprintf(out, lenOut, "reloadGateStatus: slots=%d minTable=%d maxTable=%d capacity=%d epoch=%u", nSlots,
                     minTable, maxTable, capacity, reloadGateEpoch());
        } else {
            snprintf(out, lenOut, "reloadGateStatus: result=%d", (int)iRet);
        }
    }
    RETiRet;
}

rsRetVal reloadGateGrowTest(
    const int count, const int failCount, const int timeoutMs, char *const out, const size_t lenOut) {
    int first = -1;
    DEFiRet;

    if (runConf == NULL) ABORT_FINALIZE(RS_RET_INTERNAL_ERROR);
    if (runConf->globals.reloadOnHUP != RELOAD_ON_HUP_ON) ABORT_FINALIZE(RS_RET_CONF_RELOAD_UNSUPPORTED);
    CHKiRet(reloadGateQuiesce(timeoutMs, NULL));
    pthread_mutex_lock(&regMut);
    failGrows = failCount; /* simulated out of memory on the next grows */
    pthread_mutex_unlock(&regMut);
    /* what M4 does for new actions: numbers from the high water mark, then
     * an epoch bump so that every worker grows its table on next entry */
    first = reloadGateReserveActionNbrs(count);
    reloadGateRelease(1);

finalize_it:
    if (out != NULL && lenOut > 0) {
        snprintf(out, lenOut, "reloadGateGrowTest: count=%d fail=%d first=%d capacity=%d epoch=%u result=%d", count,
                 failCount, first, loadCapacity(), reloadGateEpoch(), (int)iRet);
    }
    RETiRet;
}

/* ---------- test support ---------- */

struct gateTestBody {
    ruleset_t *rs;
    struct cnfstmt *root;
    struct cnfstmt *last;
};

struct gateTestCtx {
    struct gateTestBody *bodies;
    int n;
    int max;
};

DEFFUNC_llExecFunc(gateTestCollect) {
    struct gateTestCtx *const ctx = (struct gateTestCtx *)pParam;
    ruleset_t *const rs = (ruleset_t *)pData;
    if (ctx->n < ctx->max) {
        ctx->bodies[ctx->n].rs = rs;
        ctx->bodies[ctx->n].root = rs->root;
        ctx->bodies[ctx->n].last = rs->last;
        ++ctx->n;
    }
    return RS_RET_OK;
}

DEFFUNC_llExecFunc(gateTestCount) {
    (void)pData;
    ++*(int *)pParam;
    return RS_RET_OK;
}

/* the quiesce/swap/release loop; its only cancellation point is
 * pthread_testcancel() while the gate is not held and every body is
 * restored (the gate itself is cancellation-safe, see heldCancelState) */
static rsRetVal gateTestLoop(struct gateTestCtx *const ctx,
                             const int iterations,
                             const int timeoutMs,
                             int *const pApplied,
                             int *const pTimedOut) {
    struct cnfstmt stopStmt;
    rsRetVal iRet = RS_RET_OK;

    memset(&stopStmt, 0, sizeof(stopStmt));
    stopStmt.nodetype = S_STOP;
    for (int i = 0; i < iterations; ++i) {
        pthread_testcancel();
        iRet = reloadGateQuiesce(timeoutMs, NULL);
        if (iRet == RS_RET_TIMED_OUT) {
            ++*pTimedOut;
            iRet = RS_RET_OK;
            continue;
        }
        if (iRet != RS_RET_OK) break;
        /* Every gated worker is outside: a worker that still ran ruleset
         * code now would drop its messages. */
        for (int j = 0; j < ctx->n; ++j) {
            ctx->bodies[j].rs->root = &stopStmt;
            ctx->bodies[j].rs->last = &stopStmt;
        }
        sleepMs(1);
        for (int j = 0; j < ctx->n; ++j) {
            ctx->bodies[j].rs->root = ctx->bodies[j].root;
            ctx->bodies[j].rs->last = ctx->bodies[j].last;
        }
        reloadGateRelease(1);
        ++*pApplied;
    }
    return iRet;
}

static rsRetVal gateTestLoopCancelSafe(struct gateTestCtx *const ctx,
                                       const int iterations,
                                       const int timeoutMs,
                                       int *const pApplied,
                                       int *const pTimedOut) {
    rsRetVal ret;
    pthread_cleanup_push(free, ctx->bodies);
    ret = gateTestLoop(ctx, iterations, timeoutMs, pApplied, pTimedOut);
    pthread_cleanup_pop(0);
    return ret;
}

rsRetVal reloadGateSelfTest(const int iterations, const int timeoutMs, char *const out, const size_t lenOut) {
    struct gateTestCtx ctx = {NULL, 0, 0};
    int applied = 0;
    int timedOut = 0;
    DEFiRet;

    if (runConf == NULL) ABORT_FINALIZE(RS_RET_INTERNAL_ERROR);
    /* only the gated consumer makes the body swap safe */
    if (runConf->globals.reloadOnHUP != RELOAD_ON_HUP_ON) ABORT_FINALIZE(RS_RET_CONF_RELOAD_UNSUPPORTED);
    CHKiRet(llExecFunc(&runConf->rulesets.llRulesets, gateTestCount, &ctx.max));
    CHKmalloc(ctx.bodies = calloc((size_t)ctx.max + 1, sizeof(*ctx.bodies)));
    CHKiRet(llExecFunc(&runConf->rulesets.llRulesets, gateTestCollect, &ctx));
    iRet = gateTestLoopCancelSafe(&ctx, iterations, timeoutMs, &applied, &timedOut);

finalize_it:
    if (out != NULL && lenOut > 0) {
        snprintf(out, lenOut, "reloadGateTest: iterations=%d applied=%d timedout=%d rulesets=%d epoch=%u result=%d",
                 iterations, applied, timedOut, ctx.n, reloadGateEpoch(), (int)iRet);
    }
    free(ctx.bodies);
    RETiRet;
}
