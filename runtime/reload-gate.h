/* SPDX-License-Identifier: Apache-2.0 */

/**
 * @file reload-gate.h
 * @brief Per-batch config gate for global(config.reloadOnHUP="on").
 *
 * A config change can only be applied while no worker runs ruleset code.
 * The gate provides that point: every batch enters ruleset processing
 * through reloadGateEnter() and leaves through reloadGateLeave(). The
 * reloader (one thread at a time) asks all workers to stop at their next
 * batch boundary with reloadGateQuiesce(), changes the config while every
 * gated thread is outside, and lets them continue with reloadGateRelease().
 *
 * The gate is used only by the queue consumer variant that rsyslogd selects
 * at startup for config.reloadOnHUP="on". With "off" or "report" the queues
 * get the plain consumer and none of this code runs.
 *
 * Per batch a worker writes only its own slot and reads the shared gate
 * word, so workers never write a shared cache line on the message path.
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
#ifndef INCLUDED_RELOAD_GATE_H
#define INCLUDED_RELOAD_GATE_H

#include <stddef.h>
#include "rsyslog.h"

struct wti_s;

/** Per-worker gate state; owned by the gate, referenced from wti_t. */
struct reloadGateSlot_s;

/**
 * @brief Enter ruleset processing for one batch.
 *
 * Waits while a reload is pending. A nested entry (the same thread is
 * already inside, e.g. through a direct ruleset queue) never waits.
 * Registers the worker on its first entry.
 */
void reloadGateEnter(struct wti_s *pWti);

/** @brief Leave ruleset processing; must pair with reloadGateEnter(). */
void reloadGateLeave(struct wti_s *pWti);

/** @brief Unregister a worker that is being destructed (not inside). */
void reloadGateForget(struct wti_s *pWti);

/**
 * @brief Stop all gated workers at their next batch boundary.
 *
 * Only one reloader may hold the gate; a second caller waits for the first
 * to release it. On success every gated thread is outside ruleset code
 * until reloadGateRelease() is called.
 *
 * @param timeoutMs  how long to wait for all workers to leave
 * @param pbAbort    optional; checked between scans (e.g. shutdown request)
 * @return RS_RET_OK, RS_RET_TIMED_OUT (workers did not leave in time), or
 *         RS_RET_TERMINATE_NOW (*pbAbort was set). On failure the gate is
 *         already released again.
 *
 * The calling thread is not cancellable from the start of this call until
 * reloadGateRelease() (or until a failed call returns), so a cancelled
 * reloader can never leave workers parked.
 */
rsRetVal reloadGateQuiesce(const int timeoutMs, const int *pbAbort);

/**
 * @brief Quiesce with the configured retry policy.
 *
 * Tries up to 1 + retries times with a growing pause in between; the
 * workers run normally during the pauses.
 */
rsRetVal reloadGateQuiesceRetry(const int timeoutMs, const int retries, const int *pbAbort);

/** @brief Let parked workers continue; bBumpEpoch marks an applied change. */
void reloadGateRelease(const int bBumpEpoch);

/** @brief Current config epoch (number of applied changes). */
unsigned reloadGateEpoch(void);

/**
 * @brief Number of action numbers every worker table must cover.
 *
 * 0 unless config.reloadOnHUP="on"; then the highest action count of any
 * config since startup. wtiConstructFinalize() sizes new tables from it.
 */
int reloadGateActionCapacity(void);

/** @brief At startup with "on": raise the capacity to the running config's action count. */
void reloadGateNoteActionCount(const int nActions);

/**
 * @brief Reserve count new action numbers (M4: actions added by a reload).
 *
 * Must be called while the gate is held, followed by reloadGateRelease(1):
 * the epoch bump makes every worker grow its table before its next batch.
 * Numbers are never reused. Returns the first reserved number.
 */
int reloadGateReserveActionNbrs(const int count);

/** @brief Test support (imdiag "reloadGateStatus"): registered slots and their table sizes. */
rsRetVal reloadGateStatus(const int timeoutMs, char *out, const size_t lenOut);

/**
 * @brief Test support (imdiag "reloadGateGrowTest"): reserve count numbers
 *        and bump the epoch; the next failCount table grows fail as if out
 *        of memory (the worker must wait and retry, not run the batch).
 */
rsRetVal reloadGateGrowTest(const int count, const int failCount, const int timeoutMs, char *out, const size_t lenOut);

/**
 * @brief Test support (imdiag "reloadGateTest"): quiesce and release
 *        iterations times; while quiesced every ruleset body of the running
 *        config is replaced by "stop" and then restored.
 *
 * A worker that ran ruleset code while it should have been parked would
 * drop its messages, which the test detects as missing sequence numbers.
 *
 * @param[out] out  human readable result, NUL terminated
 */
rsRetVal reloadGateSelfTest(const int iterations, const int timeoutMs, char *out, const size_t lenOut);

#endif /* #ifndef INCLUDED_RELOAD_GATE_H */
