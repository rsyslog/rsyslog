/* SPDX-License-Identifier: Apache-2.0 */

/**
 * @file reload-describe.h
 * @brief Canonical per-object config descriptions and their comparison.
 *
 * While a config is loaded, every config object (global(), module(), input(),
 * template(), ...), every legacy $-directive and every action is recorded as
 * canonical text: parameter names in lower case and sorted, values quoted the
 * same way for RainerScript and YAML. At the end of the load, the body of
 * every ruleset is rendered from its statement tree. Two configs can then be
 * compared object by object.
 *
 * Used by global(config.reloadOnHUP="report"): on HUP the changed config is
 * loaded as a detached config and compared with the running one, and the
 * report says which objects changed and which of them a later version could
 * apply without a restart. Configs that do not use the report keep no
 * descriptions after their load.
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
#ifndef INCLUDED_RELOAD_DESCRIBE_H
#define INCLUDED_RELOAD_DESCRIBE_H

#include <stddef.h>
#include "rsyslog.h"
#include "grammar/rainerscript.h"

struct reloadDesc_s;

/** Record a config object (call before the object is processed). */
void reloadDescNoteObj(rsconf_t *cnf, const struct cnfobj *o);
/** Record a legacy $-directive line (in config order). */
void reloadDescNoteLegacy(rsconf_t *cnf, const char *line);
/** Record the parameters of an action() statement. */
void reloadDescNoteAction(rsconf_t *cnf, const void *action, const struct nvlst *lst);
/** End of load: describe the rulesets; drop everything if @p bKeep is 0. */
void reloadDescFinishLoad(rsconf_t *cnf, int bKeep);
/** Free the descriptions of @p cnf. */
void reloadDescDestruct(rsconf_t *cnf);
/** Non-zero if @p cnf holds a complete description. */
int reloadDescAvailable(const rsconf_t *cnf);

/** Result of a comparison. */
struct reloadDescDiff {
    int nLive; /**< changes a later version can apply without restart */
    int nRestart; /**< changes that need a restart */
};

/**
 * Compare two described configs.
 *
 * Writes a human-readable list of the changes to @p out, e.g.
 * "can be applied without restart: ruleset \"a\" changed; restart required:
 * global(workdirectory) changed".
 *
 * @return 0 on success, -1 if a description is missing.
 */
int reloadDescCompare(
    const rsconf_t *oldCnf, const rsconf_t *newCnf, struct reloadDescDiff *diff, char *out, size_t lenOut);

/** Developer aid: print all descriptions of @p cnf to stderr. */
void reloadDescDevPrint(const rsconf_t *cnf, const char *label);

#endif /* #ifndef INCLUDED_RELOAD_DESCRIBE_H */
