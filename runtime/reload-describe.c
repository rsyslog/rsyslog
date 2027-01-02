/* SPDX-License-Identifier: Apache-2.0 */

/* reload-describe.c - canonical per-object config descriptions
 *
 * See reload-describe.h for the overview.
 *
 * Canonical form:
 * - Parameter lists: "name=value" pairs, names in lower case, sorted by name
 *   (parameter names are case-insensitive, their order does not matter).
 *   Values are quoted strings, [..] arrays or numbers.
 * - Ruleset bodies: the statement tree after the optimizer ran, rendered as
 *   text. Both configs go through the same parser and optimizer, so equal
 *   input gives equal text. RainerScript and YAML build the same trees.
 * - Legacy $-directives: all lines verbatim, in config order, as one object.
 *   They often depend on their position, so any change counts as one change
 *   that needs a restart.
 *
 * Identity: named objects (module "load", template/ruleset/... "name",
 * timezone "id") are compared by kind and name. Objects without a name
 * (input) are compared by their whole text: a changed input shows up as one
 * removed and one added input.
 *
 * Classification ("reload class"): only ruleset bodies can be applied
 * without a restart by a later version (live reload of the processing graph,
 * plan step M4). Every other change needs a restart.
 *
 * Concurrency: all functions run on the thread that loads the config or on
 * the main thread; a description is never shared between threads.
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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdarg.h>
#include <ctype.h>
#include <libestr.h>

#include "rsyslog.h"
#include "rsconf.h"
#include "ruleset.h"
#include "linkedlist.h"
#include "translate.h"
#include "reload-describe.h"

#define KIND_RULESET "ruleset" /* the only live-capable kind */
#define KIND_RULESET_SETTINGS "ruleset settings"
#define MAX_LISTED 8 /* changes named per class in the report */
#define MAX_UNNAMED_SHOWN 60 /* characters of an unnamed object's text shown */

struct descObj {
    const char *kind; /* static string */
    char *name; /* NULL: unnamed, compared by text */
    char *text; /* NULL: could not be described */
};

struct descAct {
    const void *act;
    char *text;
};

struct reloadDesc_s {
    struct descObj *objs;
    int nObjs;
    int maxObjs;
    es_str_t *legacy; /* legacy lines, '\n' separated */
    struct descAct *acts; /* load time only */
    int nActs;
    int maxActs;
    int bBroken; /* out of memory: description incomplete */
    int bFinished;
};

/* ---------------------------------------------------------------------- */
/* helpers                                                                */
/* ---------------------------------------------------------------------- */

static struct reloadDesc_s *getDesc(rsconf_t *const cnf) {
    if (cnf == NULL) return NULL;
    if (cnf->reloadDesc == NULL) cnf->reloadDesc = calloc(1, sizeof(struct reloadDesc_s));
    return cnf->reloadDesc;
}

static int appendCstr(es_str_t **s, const char *buf) {
    return es_addBuf(s, buf, strlen(buf));
}

static int appendQuoted(es_str_t **s, const char *buf) {
    if (es_addChar(s, '"') != 0) return -1;
    for (; *buf != '\0'; ++buf) {
        int r;
        switch (*buf) {
            case '"':
            case '\\':
                r = es_addChar(s, '\\') || es_addChar(s, (unsigned char)*buf);
                break;
            case '\n':
                r = appendCstr(s, "\\n");
                break;
            case '\r':
                r = appendCstr(s, "\\r");
                break;
            case '\t':
                r = appendCstr(s, "\\t");
                break;
            default:
                r = es_addChar(s, (unsigned char)*buf);
                break;
        }
        if (r != 0) return -1;
    }
    return es_addChar(s, '"');
}

static int appendEstrQuoted(es_str_t **s, es_str_t *val) {
    char *const c = es_str2cstr(val, NULL);
    int r;
    if (c == NULL) return -1;
    r = appendQuoted(s, c);
    free(c);
    return r;
}

static char *estrToCstrAndFree(es_str_t *s) {
    char *c;
    if (s == NULL) return NULL;
    c = es_str2cstr(s, NULL);
    es_deleteStr(s);
    return c;
}

static char *lowerDup(const char *s) {
    char *const d = strdup(s);
    if (d != NULL)
        for (char *p = d; *p; ++p) *p = (char)tolower((unsigned char)*p);
    return d;
}

static int appendValue(es_str_t **out, const struct nvlst *n) {
    char nbuf[32];
    switch (n->val.datatype) {
        case 'S':
            if (n->val.d.estr == NULL) return appendCstr(out, "\"\"");
            return appendEstrQuoted(out, n->val.d.estr);
        case 'A':
            if (es_addChar(out, '[') != 0) return -1;
            /* an empty YAML array has no array object */
            for (int i = 0; n->val.d.ar != NULL && i < n->val.d.ar->nmemb; ++i) {
                if (i > 0 && es_addChar(out, ',') != 0) return -1;
                if (appendEstrQuoted(out, n->val.d.ar->arr[i]) != 0) return -1;
            }
            return es_addChar(out, ']');
        case 'N':
            snprintf(nbuf, sizeof(nbuf), "%lld", (long long)n->val.d.n);
            return appendCstr(out, nbuf);
        default:
            return -1;
    }
}

struct nvSort {
    char *name;
    const struct nvlst *n;
    int idx;
};

static int nvSortCmp(const void *const a, const void *const b) {
    const struct nvSort *const x = a;
    const struct nvSort *const y = b;
    const int r = strcmp(x->name, y->name);
    return r != 0 ? r : x->idx - y->idx;
}

/* append "name=value name=value ..." sorted by lower case name */
static int appendNvlst(es_str_t **out, const struct nvlst *lst) {
    int n = 0, i, r = -1;
    struct nvSort *arr;
    const struct nvlst *p;

    for (p = lst; p != NULL; p = p->next) ++n;
    if (n == 0) return 0;
    if ((arr = calloc((size_t)n, sizeof(*arr))) == NULL) return -1;
    for (i = 0, p = lst; p != NULL; p = p->next, ++i) {
        char *const c = es_str2cstr(p->name, NULL);
        arr[i].name = (c == NULL) ? NULL : lowerDup(c);
        free(c);
        if (arr[i].name == NULL) goto done;
        arr[i].n = p;
        arr[i].idx = i;
    }
    qsort(arr, (size_t)n, sizeof(*arr), nvSortCmp);
    for (i = 0; i < n; ++i) {
        if (i > 0 && es_addChar(out, ' ') != 0) goto done;
        if (appendCstr(out, arr[i].name) != 0 || es_addChar(out, '=') != 0 || appendValue(out, arr[i].n) != 0)
            goto done;
    }
    r = 0;
done:
    for (i = 0; i < n; ++i) free(arr[i].name);
    free(arr);
    return r;
}

static char *nvlstToText(const struct nvlst *lst) {
    es_str_t *s = es_newStr(128);
    if (s == NULL) return NULL;
    if (appendNvlst(&s, lst) != 0) {
        es_deleteStr(s);
        return NULL;
    }
    return estrToCstrAndFree(s);
}

/* string value of parameter @p name, or NULL */
static char *paramValue(const struct nvlst *lst, const char *name) {
    for (; lst != NULL; lst = lst->next) {
        if (lst->val.datatype != 'S') continue;
        /* parameter names are case-insensitive */
        char *const c = es_str2cstr(lst->name, NULL);
        if (c != NULL && !strcasecmp(c, name)) {
            free(c);
            return es_str2cstr(lst->val.d.estr, NULL);
        }
        free(c);
    }
    return NULL;
}

/* add or (for named objects) replace an object; takes ownership of name/text */
static void addObj(struct reloadDesc_s *const d, const char *kind, char *name, char *text, const int bNeedText) {
    if (d == NULL) {
        free(name);
        free(text);
        return;
    }
    if (bNeedText && text == NULL) d->bBroken = 1;
    if (name != NULL) {
        for (int i = 0; i < d->nObjs; ++i) {
            if (d->objs[i].name != NULL && !strcmp(d->objs[i].kind, kind) && !strcmp(d->objs[i].name, name)) {
                free(d->objs[i].text);
                d->objs[i].text = text;
                free(name);
                return;
            }
        }
    }
    if (d->nObjs == d->maxObjs) {
        const int nmax = d->maxObjs == 0 ? 32 : d->maxObjs * 2;
        struct descObj *const n = realloc(d->objs, sizeof(*n) * (size_t)nmax);
        if (n == NULL) {
            d->bBroken = 1;
            free(name);
            free(text);
            return;
        }
        d->objs = n;
        d->maxObjs = nmax;
    }
    d->objs[d->nObjs].kind = kind;
    d->objs[d->nObjs].name = name;
    d->objs[d->nObjs].text = text;
    ++d->nObjs;
}

/* ---------------------------------------------------------------------- */
/* recording during the load                                              */
/* ---------------------------------------------------------------------- */

static const char *objKind(const enum cnfobjType t, const char **nameParam) {
    *nameParam = "name";
    switch (t) {
        case CNFOBJ_MODULE:
            *nameParam = "load";
            return "module";
        case CNFOBJ_INPUT:
            *nameParam = NULL;
            return "input";
        case CNFOBJ_TPL:
            return "template";
        case CNFOBJ_RULESET:
            return KIND_RULESET_SETTINGS;
        case CNFOBJ_MAINQ:
            *nameParam = NULL;
            return "main_queue";
        case CNFOBJ_LOOKUP_TABLE:
            return "lookup_table";
        case CNFOBJ_PARSER:
            return "parser";
        case CNFOBJ_TIMEZONE:
            *nameParam = "id";
            return "timezone";
        case CNFOBJ_DYN_STATS:
            return "dyn_stats";
        case CNFOBJ_PERCTILE_STATS:
            return "percentile_stats";
        case CNFOBJ_RATELIMIT:
            return "ratelimit";
        case CNFOBJ_GLOBAL:
        case CNFOBJ_ACTION:
        case CNFOBJ_PROPERTY:
        case CNFOBJ_CONSTANT:
        default:
            return NULL;
    }
}

void reloadDescNoteObj(rsconf_t *const cnf, const struct cnfobj *const o) {
    struct reloadDesc_s *const d = getDesc(cnf);
    const char *nameParam;
    const char *kind;
    char *name = NULL;
    es_str_t *s;

    if (d == NULL || o == NULL) return;
    if (o->objType == CNFOBJ_GLOBAL) {
        /* one object per parameter: global() may be given several times */
        for (const struct nvlst *n = o->nvlst; n != NULL; n = n->next) {
            char *const c = es_str2cstr(n->name, NULL);
            char *lname = (c == NULL) ? NULL : lowerDup(c);
            es_str_t *v = es_newStr(32);
            free(c);
            if (lname == NULL || v == NULL || appendValue(&v, n) != 0) {
                free(lname);
                if (v != NULL) es_deleteStr(v);
                d->bBroken = 1;
                continue;
            }
            addObj(d, "global", lname, estrToCstrAndFree(v), 1);
        }
        return;
    }
    kind = objKind(o->objType, &nameParam);
    if (kind == NULL) return;
    if (o->objType == CNFOBJ_MAINQ) {
        name = strdup("");
        if (name == NULL) d->bBroken = 1;
    } else if (nameParam != NULL) {
        name = paramValue(o->nvlst, nameParam);
        /* the module name decides; the path used to load it does not */
        if (name != NULL && o->objType == CNFOBJ_MODULE) {
            const char *const base = strrchr(name, '/');
            if (base != NULL) memmove(name, base + 1, strlen(base + 1) + 1);
        }
    }
    if ((s = es_newStr(128)) == NULL) {
        free(name);
        d->bBroken = 1;
        return;
    }
    int r = appendNvlst(&s, o->nvlst);
    for (const struct objlst *sub = o->subobjs; r == 0 && sub != NULL; sub = sub->next) {
        const char *const t = sub->obj->objType == CNFOBJ_PROPERTY   ? " property("
                              : sub->obj->objType == CNFOBJ_CONSTANT ? " constant("
                                                                     : " object(";
        r = appendCstr(&s, t) || appendNvlst(&s, sub->obj->nvlst) || es_addChar(&s, ')');
    }
    if (r != 0) {
        es_deleteStr(s);
        s = NULL;
    }
    addObj(d, kind, name, estrToCstrAndFree(s), 1);
}

void reloadDescNoteLegacy(rsconf_t *const cnf, const char *const line) {
    struct reloadDesc_s *const d = getDesc(cnf);
    if (d == NULL || line == NULL) return;
    if (d->legacy == NULL && (d->legacy = es_newStr(128)) == NULL) {
        d->bBroken = 1;
        return;
    }
    if (appendCstr(&d->legacy, line) != 0 || es_addChar(&d->legacy, '\n') != 0) d->bBroken = 1;
}

void reloadDescNoteAction(rsconf_t *const cnf, const void *const action, const struct nvlst *const lst) {
    struct reloadDesc_s *const d = getDesc(cnf);
    char *text;

    if (d == NULL || action == NULL || lst == NULL) return;
    if (d->nActs == d->maxActs) {
        const int nmax = d->maxActs == 0 ? 32 : d->maxActs * 2;
        struct descAct *const n = realloc(d->acts, sizeof(*n) * (size_t)nmax);
        if (n == NULL) {
            d->bBroken = 1;
            return;
        }
        d->acts = n;
        d->maxActs = nmax;
    }
    text = nvlstToText(lst);
    if (text == NULL) {
        d->bBroken = 1;
        return;
    }
    d->acts[d->nActs].act = action;
    d->acts[d->nActs].text = text;
    ++d->nActs;
}

/* ---------------------------------------------------------------------- */
/* ruleset bodies                                                         */
/* ---------------------------------------------------------------------- */

static const char *findAct(const struct reloadDesc_s *const d, const void *const act) {
    for (int i = 0; i < d->nActs; ++i)
        if (d->acts[i].act == act) return d->acts[i].text;
    return NULL;
}

static int appendStmts(es_str_t **out, const struct reloadDesc_s *d, const struct cnfstmt *stmt);

static int appendBlock(es_str_t **out, const struct reloadDesc_s *const d, const struct cnfstmt *const stmt) {
    if (es_addChar(out, '{') != 0) return -1;
    if (appendStmts(out, d, stmt) != 0) return -1;
    return es_addChar(out, '}');
}

static int appendStmts(es_str_t **out, const struct reloadDesc_s *const d, const struct cnfstmt *stmt) {
    char hex[4];
    for (; stmt != NULL; stmt = stmt->next) {
        int r = 0;
        switch (stmt->nodetype) {
            case S_STOP:
                r = appendCstr(out, "stop;");
                break;
            case S_NOP:
                r = appendCstr(out, "nop;");
                break;
            case S_ACT: {
                const char *const t = findAct(d, stmt->d.act);
                if (t != NULL) {
                    r = appendCstr(out, "action(") || appendCstr(out, t) || appendCstr(out, ");");
                } else if (stmt->printable != NULL) {
                    r = appendCstr(out, "legacy-action(") || appendQuoted(out, (const char *)stmt->printable) ||
                        appendCstr(out, ");");
                } else {
                    r = -1;
                }
            } break;
            case S_SET:
                r = appendCstr(out, stmt->d.s_set.force_reset ? "reset " : "set ") ||
                    appendCstr(out, (const char *)stmt->d.s_set.varname) || es_addChar(out, '=') ||
                    rsconfTranslateExprToString(out, stmt->d.s_set.expr) || es_addChar(out, ';');
                break;
            case S_UNSET:
                r = appendCstr(out, "unset ") || appendCstr(out, (const char *)stmt->d.s_unset.varname) ||
                    es_addChar(out, ';');
                break;
            case S_CALL:
                r = appendCstr(out, "call ") || appendEstrQuoted(out, stmt->d.s_call.name) || es_addChar(out, ';');
                break;
            case S_CALL_INDIRECT:
                r = appendCstr(out, "call_indirect ") || rsconfTranslateExprToString(out, stmt->d.s_call_ind.expr) ||
                    es_addChar(out, ';');
                break;
            case S_IF:
                r = appendCstr(out, "if ") || rsconfTranslateExprToString(out, stmt->d.s_if.expr) ||
                    appendCstr(out, " then ") || appendBlock(out, d, stmt->d.s_if.t_then);
                if (r == 0 && stmt->d.s_if.t_else != NULL)
                    r = appendCstr(out, " else ") || appendBlock(out, d, stmt->d.s_if.t_else);
                break;
            case S_FOREACH:
                r = appendCstr(out, "foreach (") || appendCstr(out, stmt->d.s_foreach.iter->var) ||
                    appendCstr(out, " in ") || rsconfTranslateExprToString(out, stmt->d.s_foreach.iter->collection) ||
                    appendCstr(out, ") do ") || appendBlock(out, d, stmt->d.s_foreach.body);
                break;
            case S_PRIFILT:
                r = appendCstr(out, "prifilt(");
                for (int i = 0; r == 0 && i <= LOG_NFACILITIES; ++i) {
                    snprintf(hex, sizeof(hex), "%02x", stmt->d.s_prifilt.pmask[i]);
                    r = appendCstr(out, hex);
                }
                if (r == 0) r = appendCstr(out, ") then ") || appendBlock(out, d, stmt->d.s_prifilt.t_then);
                if (r == 0 && stmt->d.s_prifilt.t_else != NULL)
                    r = appendCstr(out, " else ") || appendBlock(out, d, stmt->d.s_prifilt.t_else);
                break;
            case S_PROPFILT:
                if (stmt->printable == NULL) return -1;
                r = appendCstr(out, "propfilt(") || appendQuoted(out, (const char *)stmt->printable) ||
                    appendCstr(out, ") then ") || appendBlock(out, d, stmt->d.s_propfilt.t_then);
                if (r == 0 && stmt->d.s_propfilt.t_else != NULL)
                    r = appendCstr(out, " else ") || appendBlock(out, d, stmt->d.s_propfilt.t_else);
                break;
            case S_RELOAD_LOOKUP_TABLE:
                r = appendCstr(out, "reload_lookup_table(") ||
                    appendQuoted(out, (const char *)stmt->d.s_reload_lookup_table.table_name) || es_addChar(out, ',') ||
                    appendQuoted(out, stmt->d.s_reload_lookup_table.stub_value == NULL
                                          ? ""
                                          : (const char *)stmt->d.s_reload_lookup_table.stub_value) ||
                    appendCstr(out, ");");
                break;
            default:
                return -1;
        }
        if (r != 0) return -1;
    }
    return 0;
}

void reloadDescFinishLoad(rsconf_t *const cnf, const int bKeep) {
    struct reloadDesc_s *d;
    linkedListCookie_t cookie = NULL;
    ruleset_t *rs;

    if (cnf == NULL) return;
    if (!bKeep) {
        reloadDescDestruct(cnf);
        return;
    }
    if ((d = getDesc(cnf)) == NULL) return;
    while (llGetNextElt(&cnf->rulesets.llRulesets, &cookie, (void **)&rs) == RS_RET_OK) {
        es_str_t *s = es_newStr(256);
        char *name = strdup(rs->pszName == NULL ? "" : (const char *)rs->pszName);
        if (s != NULL && appendStmts(&s, d, rs->root) != 0) {
            es_deleteStr(s);
            s = NULL; /* cannot be described: compared as "changed" */
        }
        if (name == NULL) {
            if (s != NULL) es_deleteStr(s);
            d->bBroken = 1;
            continue;
        }
        addObj(d, KIND_RULESET, name, estrToCstrAndFree(s), 0);
    }
    /* the action texts are part of the ruleset texts now */
    for (int i = 0; i < d->nActs; ++i) free(d->acts[i].text);
    free(d->acts);
    d->acts = NULL;
    d->nActs = d->maxActs = 0;
    d->bFinished = 1;
}

void reloadDescDestruct(rsconf_t *const cnf) {
    struct reloadDesc_s *d;
    if (cnf == NULL || (d = cnf->reloadDesc) == NULL) return;
    for (int i = 0; i < d->nObjs; ++i) {
        free(d->objs[i].name);
        free(d->objs[i].text);
    }
    free(d->objs);
    for (int i = 0; i < d->nActs; ++i) free(d->acts[i].text);
    free(d->acts);
    if (d->legacy != NULL) es_deleteStr(d->legacy);
    free(d);
    cnf->reloadDesc = NULL;
}

int reloadDescAvailable(const rsconf_t *const cnf) {
    return cnf != NULL && cnf->reloadDesc != NULL && cnf->reloadDesc->bFinished && !cnf->reloadDesc->bBroken;
}

/* ---------------------------------------------------------------------- */
/* comparison                                                             */
/* ---------------------------------------------------------------------- */

struct changeList {
    char *buf;
    size_t len;
    size_t pos;
    int n;
};

static void listAdd(struct changeList *const l, const struct descObj *const o, const char *what) {
    char shown[MAX_UNNAMED_SHOWN + 4];
    int w;

    ++l->n;
    if (l->n > MAX_LISTED || l->pos >= l->len) return;
    if (o == NULL) {
        w = snprintf(l->buf + l->pos, l->len - l->pos, "%slegacy $-directives %s", l->n > 1 ? ", " : "", what);
    } else if (o->name != NULL && !strcmp(o->kind, "global")) {
        w = snprintf(l->buf + l->pos, l->len - l->pos, "%sglobal(%s) %s", l->n > 1 ? ", " : "", o->name, what);
    } else if (o->name != NULL) {
        w = snprintf(l->buf + l->pos, l->len - l->pos, "%s%s%s%s%s %s", l->n > 1 ? ", " : "", o->kind,
                     o->name[0] ? " \"" : "", o->name, o->name[0] ? "\"" : "", what);
    } else {
        const char *const t = o->text == NULL ? "" : o->text;
        snprintf(shown, sizeof(shown), "%.*s%s", MAX_UNNAMED_SHOWN, t, strlen(t) > MAX_UNNAMED_SHOWN ? "..." : "");
        w = snprintf(l->buf + l->pos, l->len - l->pos, "%s%s(%s) %s", l->n > 1 ? ", " : "", o->kind, shown, what);
    }
    if (w < 0) return;
    l->pos += (size_t)w;
    if (l->pos >= l->len) l->pos = l->len - 1;
}

static void listFinish(struct changeList *const l) {
    if (l->n > MAX_LISTED && l->pos < l->len)
        l->pos += (size_t)snprintf(l->buf + l->pos, l->len - l->pos, " and %d more", l->n - MAX_LISTED);
    if (l->pos >= l->len) l->pos = l->len - 1;
}

static int sameText(const char *const a, const char *const b) {
    return a != NULL && b != NULL && !strcmp(a, b);
}

static int isLive(const struct descObj *const o) {
    return !strcmp(o->kind, KIND_RULESET) && o->text != NULL;
}

/* ruleset() without any setting besides its name: nothing that the ruleset
 * body entry does not already report
 */
static int isPlainRulesetSettings(const struct descObj *const o) {
    char expect[512];
    if (o == NULL || strcmp(o->kind, KIND_RULESET_SETTINGS) || o->name == NULL || o->text == NULL) return 0;
    if (strchr(o->name, '"') != NULL || strchr(o->name, '\\') != NULL) return 0;
    snprintf(expect, sizeof(expect), "name=\"%s\"", o->name);
    return !strcmp(o->text, expect);
}

int reloadDescCompare(const rsconf_t *const oldCnf,
                      const rsconf_t *const newCnf,
                      struct reloadDescDiff *const diff,
                      char *const out,
                      const size_t lenOut) {
    const struct reloadDesc_s *const o = oldCnf == NULL ? NULL : oldCnf->reloadDesc;
    const struct reloadDesc_s *const n = newCnf == NULL ? NULL : newCnf->reloadDesc;
    char liveBuf[1024] = "";
    char restartBuf[1024] = "";
    struct changeList live = {liveBuf, sizeof(liveBuf), 0, 0};
    struct changeList restart = {restartBuf, sizeof(restartBuf), 0, 0};
    char *used = NULL;

    if (!reloadDescAvailable(oldCnf) || !reloadDescAvailable(newCnf) || lenOut == 0) return -1;
    if ((used = calloc((size_t)o->nObjs + 1, 1)) == NULL) return -1;

    for (int i = 0; i < n->nObjs; ++i) {
        const struct descObj *const no = &n->objs[i];
        int j;
        for (j = 0; j < o->nObjs; ++j) {
            const struct descObj *const oo = &o->objs[j];
            if (used[j] || strcmp(oo->kind, no->kind)) continue;
            if (no->name != NULL ? (oo->name != NULL && !strcmp(oo->name, no->name))
                                 : (oo->name == NULL && sameText(oo->text, no->text)))
                break;
        }
        if (j == o->nObjs) {
            if (!isPlainRulesetSettings(no)) listAdd(isLive(no) ? &live : &restart, no, "added");
            continue;
        }
        used[j] = 1;
        if (!sameText(o->objs[j].text, no->text)) {
            listAdd(isLive(no) && isLive(&o->objs[j]) ? &live : &restart, no,
                    (no->text == NULL || o->objs[j].text == NULL) ? "changed (cannot be compared)" : "changed");
        }
    }
    for (int j = 0; j < o->nObjs; ++j)
        if (!used[j] && !isPlainRulesetSettings(&o->objs[j]))
            listAdd(isLive(&o->objs[j]) ? &live : &restart, &o->objs[j], "removed");
    {
        const char *const ol = o->legacy == NULL ? NULL : (const char *)es_getBufAddr(o->legacy);
        const char *const nl = n->legacy == NULL ? NULL : (const char *)es_getBufAddr(n->legacy);
        const size_t olen = o->legacy == NULL ? 0 : es_strlen(o->legacy);
        const size_t nlen = n->legacy == NULL ? 0 : es_strlen(n->legacy);
        if (olen != nlen || (olen > 0 && memcmp(ol, nl, olen))) listAdd(&restart, NULL, "changed");
    }
    free(used);
    listFinish(&live);
    listFinish(&restart);

    diff->nLive = live.n;
    diff->nRestart = restart.n;
    if (live.n > 0 && restart.n > 0) {
        snprintf(out, lenOut, "restart required: %s; without restart in a later version: %s", restartBuf, liveBuf);
    } else if (restart.n > 0) {
        snprintf(out, lenOut, "restart required: %s", restartBuf);
    } else if (live.n > 0) {
        snprintf(out, lenOut, "%s", liveBuf);
    } else {
        out[0] = '\0';
    }
    return 0;
}

void reloadDescDevPrint(const rsconf_t *const cnf, const char *const label) {
    const struct reloadDesc_s *const d = cnf == NULL ? NULL : cnf->reloadDesc;
    if (d == NULL) {
        fprintf(stderr, "rsyslogd: dev: %s: no config description\n", label);
        return;
    }
    fprintf(stderr, "rsyslogd: dev: %s: description %s\n", label, reloadDescAvailable(cnf) ? "complete" : "incomplete");
    for (int i = 0; i < d->nObjs; ++i)
        fprintf(stderr, "rsyslogd: dev: %s: desc %s %s%s%s: %s\n", label, d->objs[i].kind,
                d->objs[i].name == NULL ? "" : "\"", d->objs[i].name == NULL ? "-" : d->objs[i].name,
                d->objs[i].name == NULL ? "" : "\"", d->objs[i].text == NULL ? "(not describable)" : d->objs[i].text);
    if (d->legacy != NULL)
        fprintf(stderr, "rsyslogd: dev: %s: desc legacy: %.*s\n", label, (int)es_strlen(d->legacy),
                (const char *)es_getBufAddr(d->legacy));
}
