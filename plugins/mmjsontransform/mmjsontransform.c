/* SPDX-License-Identifier: Apache-2.0 */

/* mmjsontransform.c
 * Transform dotted JSON keys into nested containers.
 *
 * Concurrency & Locking:
 * - Input/output descriptors and mode are immutable after instantiation.
 * - Optional YAML policy state is shared across workers and protected by
 *   ``policyLock`` whenever policy rules are read or reloaded.
 * - An output in $/, only allowed with overwriteOnConflict, is replaced by
 *   one msgAddJSON() call under the global variables lock.
 * - A property transformed in place is rewritten by msgRewriteJSON() under
 *   the mutex of its tree, so jsontransformApply() logs nothing.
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

#include <json.h>
#include <json_object_iterator.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <limits.h>
#include <string.h>
#include <strings.h>
#include <errno.h>
#include <sys/stat.h>
#ifdef HAVE_LIBYAML
    #include <yaml.h>
#endif

#include "rsyslog.h"
#include "conf.h"
#include "errmsg.h"
#include "parserif.h"
#include "module-template.h"
#include "rswatch.h"
#include "syslogd-types.h"

MODULE_TYPE_OUTPUT;
MODULE_TYPE_NOKEEP;
MODULE_CNFNAME("mmjsontransform")

DEF_OMOD_STATIC_DATA;

/**
 * @brief Per-action configuration shared across all workers.
 *
 * The descriptors identify the input JSON property to read and the
 * output slot that receives the transformed tree.  The structure is
 * immutable after instantiation, so workers can access it without
 * additional locking.
 */
typedef enum mmjsontransformMode {
    MMJSONTRANSFORM_MODE_UNFLATTEN = 0,
    MMJSONTRANSFORM_MODE_FLATTEN,
} mmjsontransformMode_t;

typedef struct jsontransformConflict {
    sbool occurred; /**< Whether a hierarchy conflict was detected. */
    char *detail; /**< Human-readable description of the conflict. */
    sbool overwrite; /**< Whether a later value replaces an incompatible one. */
} jsontransformConflict_t;

typedef struct renameRule {
    char *from;
    char *to;
} renameRule_t;

typedef struct _instanceData {
    msgPropDescr_t *inputProp;
    msgPropDescr_t *outputProp;
    mmjsontransformMode_t mode;
    sbool overwrite;
    sbool inPlace;
    char *policyPath;
    sbool hasPolicyMode;
    mmjsontransformMode_t policyMode;
    char **dropKeys;
    size_t nDropKeys;
    struct json_object *dropKeySet;
    renameRule_t *renameRules;
    size_t nRenameRules;
    struct json_object *renameMap;
    time_t policyMtime;
    sbool policyWatch;
    unsigned int policyWatchDebounceMs;
    sbool reportFailures;
    rswatch_handle_t *policyWatchHandle;
    pthread_mutex_t policyLock;
} instanceData;

/**
 * @brief Per-worker view of the action configuration.
 *
 * Workers only store a pointer to the shared instanceData so no
 * additional teardown is required when a worker exits.
 */
typedef struct wrkrInstanceData {
    instanceData *pData;
} wrkrInstanceData_t;

struct modConfData_s {
    rsconf_t *pConf;
};

static modConfData_t *loadModConf = NULL;
static modConfData_t *runModConf = NULL;

/**
 * @brief Insert a value using a dotted key path into a destination object.
 *
 * @param dest Destination JSON object that receives new containers.
 * @param path Dotted path expressed as ``segment.segment``.
 * @param value Ownership-transferred value inserted or merged at the leaf.
 * @param pConflict Optional flag that is set when incompatible hierarchies
 *        prevent inserting the value.
 */
static rsRetVal jsontransformInsertDotted(struct json_object *dest,
                                          const char *path,
                                          struct json_object *value,
                                          jsontransformConflict_t *conflict);
/**
 * @brief Recursively rewrite arbitrary JSON values, expanding dotted keys.
 */
static rsRetVal jsontransformRewriteValue(struct json_object *value,
                                          struct json_object **out,
                                          jsontransformConflict_t *conflict,
                                          const char *contextPath);
/**
 * @brief Rewrite a JSON object and merge dotted keys into nested containers.
 */
static rsRetVal jsontransformRewriteObject(struct json_object *src,
                                           struct json_object **out,
                                           jsontransformConflict_t *conflict,
                                           const char *contextPath);
/**
 * @brief Rewrite each element of a JSON array and propagate conflicts.
 */
static rsRetVal jsontransformRewriteArray(struct json_object *src,
                                          struct json_object **out,
                                          jsontransformConflict_t *conflict,
                                          const char *contextPath);
/**
 * @brief Merge ``source`` object members into ``dest`` respecting conflicts.
 */
static rsRetVal jsontransformMergeObjects(struct json_object *dest,
                                          struct json_object *source,
                                          jsontransformConflict_t *conflict,
                                          const char *contextPath);
/**
 * @brief Flatten an object by collapsing nested containers into dotted keys.
 */
static rsRetVal jsontransformFlattenObject(struct json_object *src,
                                           struct json_object **out,
                                           jsontransformConflict_t *conflict);
/**
 * @brief Flatten a JSON value, recursing into objects and arrays.
 */
static rsRetVal jsontransformFlattenValue(struct json_object *value,
                                          struct json_object **out,
                                          jsontransformConflict_t *conflict,
                                          const char *contextPath);
/**
 * @brief Flatten array elements and propagate conflicts.
 */
static rsRetVal jsontransformFlattenArray(struct json_object *src,
                                          struct json_object **out,
                                          jsontransformConflict_t *conflict,
                                          const char *contextPath);
/**
 * @brief Append flattened members of ``src`` into ``dest`` with optional prefix.
 */
static rsRetVal jsontransformFlattenInto(struct json_object *src,
                                         struct json_object *dest,
                                         const char *prefix,
                                         jsontransformConflict_t *conflict);
/**
 * @brief Record conflict details if not already set.
 */
static rsRetVal jsontransformConflictSet(jsontransformConflict_t *conflict, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));
/**
 * @brief Release any resources captured in the conflict descriptor.
 */
static void jsontransformConflictCleanup(jsontransformConflict_t *conflict);
/**
 * @brief Whether a later value replaces an incompatible one, see overwriteOnConflict.
 */
static inline sbool jsontransformOverwrite(const jsontransformConflict_t *conflict) {
    return conflict != NULL && conflict->overwrite;
}
/**
 * @brief Allocate a dotted path string combining prefix and segment.
 */
static rsRetVal jsontransformBuildPath(char **out, const char *prefix, const char *segment);
static rsRetVal jsontransformParseModeValue(const char *mode, mmjsontransformMode_t *outMode);
static const char *jsontransformTargetInContext(const char *target, const char *contextPath);
static rsRetVal jsontransformApplyPolicyRules(struct json_object *src,
                                              struct json_object **out,
                                              const instanceData *pData,
                                              jsontransformConflict_t *conflict,
                                              const char *contextPath);
static rsRetVal jsontransformLoadPolicy(instanceData *pData, const char *policyPath);
static void jsontransformFreePolicy(instanceData *pData);
static rsRetVal jsontransformMaybeReloadPolicy(instanceData *pData, const char *trigger);
static rsRetVal jsontransformReloadPolicy(instanceData *pData, const char *trigger);
static void jsontransformPolicyWatchCb(void *ctx, const char *trigger);
static rsRetVal jsontransformParseDurationMillis(const char *value, unsigned int *out);

static struct cnfparamdescr actpdescr[] = {
    {"input", eCmdHdlrString, 0},          {"output", eCmdHdlrString, 0},
    {"mode", eCmdHdlrString, 0},           {"policy", eCmdHdlrString, 0},
    {"policyWatch", eCmdHdlrBinary, 0},    {"policyWatchDebounce", eCmdHdlrString, 0},
    {"reportFailures", eCmdHdlrBinary, 0}, {"overwriteOnConflict", eCmdHdlrBinary, 0},
};
static struct cnfparamblk actpblk = {CNFPARAMBLK_VERSION, sizeof(actpdescr) / sizeof(struct cnfparamdescr), actpdescr};

/**
 * @brief Compare two JSON values for semantic equality.
 */
static sbool jsontransformValuesEqual(struct json_object *lhs, struct json_object *rhs);

BEGINbeginCnfLoad
    CODESTARTbeginCnfLoad;
    loadModConf = pModConf;
    pModConf->pConf = pConf;
ENDbeginCnfLoad

BEGINendCnfLoad
    CODESTARTendCnfLoad;
ENDendCnfLoad

BEGINcheckCnf
    CODESTARTcheckCnf;
ENDcheckCnf

BEGINactivateCnf
    CODESTARTactivateCnf;
    runModConf = pModConf;
ENDactivateCnf

BEGINfreeCnf
    CODESTARTfreeCnf;
ENDfreeCnf

BEGINdoHUP
    CODESTARTdoHUP;
    if (pData->policyPath != NULL) {
        jsontransformReloadPolicy(pData, "HUP");
    }
ENDdoHUP

BEGINcreateInstance
    CODESTARTcreateInstance;
    pData->inputProp = NULL;
    pData->outputProp = NULL;
    pData->mode = MMJSONTRANSFORM_MODE_UNFLATTEN;
    pData->overwrite = 0;
    pData->inPlace = 0;
    pData->policyPath = NULL;
    pData->hasPolicyMode = 0;
    pData->policyMode = MMJSONTRANSFORM_MODE_UNFLATTEN;
    pData->dropKeys = NULL;
    pData->nDropKeys = 0;
    pData->dropKeySet = NULL;
    pData->renameRules = NULL;
    pData->nRenameRules = 0;
    pData->renameMap = NULL;
    pData->policyMtime = 0;
    pData->policyWatch = 0;
    pData->reportFailures = 1;
    pData->policyWatchDebounceMs = 5000U;
    pData->policyWatchHandle = NULL;
    pthread_mutex_init(&pData->policyLock, NULL);
ENDcreateInstance

BEGINfreeInstance
    CODESTARTfreeInstance;
    if (pData->inputProp != NULL) {
        msgPropDescrDestruct(pData->inputProp);
        free(pData->inputProp);
    }
    if (pData->outputProp != NULL) {
        msgPropDescrDestruct(pData->outputProp);
        free(pData->outputProp);
    }
    if (pData->policyWatchHandle != NULL) {
        rswatchUnregister(pData->policyWatchHandle);
        pData->policyWatchHandle = NULL;
    }
    if (pData->policyPath != NULL) {
        free(pData->policyPath);
    }
    jsontransformFreePolicy(pData);
    pthread_mutex_destroy(&pData->policyLock);
ENDfreeInstance

BEGINcreateWrkrInstance
    CODESTARTcreateWrkrInstance;
    pWrkrData->pData = pData;
ENDcreateWrkrInstance

BEGINfreeWrkrInstance
    CODESTARTfreeWrkrInstance;
ENDfreeWrkrInstance

BEGINisCompatibleWithFeature
    CODESTARTisCompatibleWithFeature;
ENDisCompatibleWithFeature

BEGINdbgPrintInstInfo
    CODESTARTdbgPrintInstInfo;
    DBGPRINTF("mmjsontransform\n");
ENDdbgPrintInstInfo

BEGINtryResume
    CODESTARTtryResume;
    if (pWrkrData->pData->policyPath != NULL) {
        jsontransformReloadPolicy(pWrkrData->pData, "resume");
    }
ENDtryResume

static sbool jsontransformValuesEqual(struct json_object *lhs, struct json_object *rhs) {
    if (lhs == rhs) {
        return 1;
    }
    if (lhs == NULL || rhs == NULL) {
        return 0;
    }

    enum json_type lhsType = json_object_get_type(lhs);
    enum json_type rhsType = json_object_get_type(rhs);
    if (lhsType != rhsType) {
        return 0;
    }

    switch (lhsType) {
        case json_type_object: {
            if (json_object_object_length(lhs) != json_object_object_length(rhs)) {
                return 0;
            }
            struct json_object_iterator it = json_object_iter_begin(lhs);
            struct json_object_iterator itEnd = json_object_iter_end(lhs);
            for (; !json_object_iter_equal(&it, &itEnd); json_object_iter_next(&it)) {
                const char *name = json_object_iter_peek_name(&it);
                struct json_object *lhsVal = json_object_iter_peek_value(&it);
                struct json_object *rhsVal;
                if (!json_object_object_get_ex(rhs, name, &rhsVal)) {
                    return 0;
                }
                if (!jsontransformValuesEqual(lhsVal, rhsVal)) {
                    return 0;
                }
            }
            return 1;
        }
        case json_type_array: {
            int len = json_object_array_length(lhs);
            if (len != json_object_array_length(rhs)) {
                return 0;
            }
            for (int i = 0; i < len; ++i) {
                if (!jsontransformValuesEqual(json_object_array_get_idx(lhs, i), json_object_array_get_idx(rhs, i))) {
                    return 0;
                }
            }
            return 1;
        }
        case json_type_string:
            return strcmp(json_object_get_string(lhs), json_object_get_string(rhs)) == 0;
        case json_type_int:
            return json_object_get_int64(lhs) == json_object_get_int64(rhs);
#ifdef json_type_uint64
        case json_type_uint64:
            return json_object_get_uint64(lhs) == json_object_get_uint64(rhs);
#endif
        case json_type_double:
            return json_object_get_double(lhs) == json_object_get_double(rhs);
        case json_type_boolean:
            return json_object_get_boolean(lhs) == json_object_get_boolean(rhs);
        case json_type_null:
            return 1;
        default:
            return strcmp(json_object_get_string(lhs), json_object_get_string(rhs)) == 0;
    }
}

/* Whether the last component of a property name is an array subscript, such
 * as "!list[0]". msg.c reads that element, but writes a member "list[0]". */
static int jsontransformEndsWithSubscript(const char *const name) {
    const char *const lastSep = strrchr(name, '!');
    const char *const bracket = strchr(lastSep == NULL ? name : lastSep, '[');
    size_t digits;

    if (bracket == NULL) return 0;
    digits = strspn(bracket + 1, "0123456789");
    return digits > 0 && !strcmp(bracket + 1 + digits, "]");
}

BEGINnewActInst
    struct cnfparamvals *pvals;
    int i;
    unsigned int policyWatchDebounceMs = 5000U;
    CODESTARTnewActInst;
    if ((pvals = nvlstGetParams(lst, &actpblk, NULL)) == NULL) {
        ABORT_FINALIZE(RS_RET_MISSING_CNFPARAMS);
    }

    CODE_STD_STRING_REQUESTnewActInst(1);
    CHKiRet(OMSRsetEntry(*ppOMSR, 0, NULL, OMSR_TPL_AS_MSG));
    CHKiRet(createInstance(&pData));

    for (i = 0; i < actpblk.nParams; ++i) {
        if (!pvals[i].bUsed) continue;
        if (!strcmp(actpblk.descr[i].name, "input")) {
            char *name = es_str2cstr(pvals[i].val.d.estr, NULL);
            if (name == NULL) {
                ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
            }
            if (name[0] != '$') {
                parser_errmsg("mmjsontransform: input name '%s' must start with '$'", name);
                free(name);
                ABORT_FINALIZE(RS_RET_INVALID_VAR);
            }
            if (pData->inputProp == NULL) {
                CHKmalloc(pData->inputProp = malloc(sizeof(msgPropDescr_t)));
            }
            CHKiRet(msgPropDescrFill(pData->inputProp, (uchar *)name, strlen(name)));
            free(name);
        } else if (!strcmp(actpblk.descr[i].name, "output")) {
            char *name = es_str2cstr(pvals[i].val.d.estr, NULL);
            if (name == NULL) {
                ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
            }
            if (name[0] == '$') {
                memmove(name, name + 1, strlen(name));
            }
            if (name[0] != '!' && name[0] != '.' && name[0] != '/') {
                parser_errmsg("mmjsontransform: output name '%s' must start with '$!' or '$.'", name);
                free(name);
                ABORT_FINALIZE(RS_RET_INVALID_VAR);
            }
            if (pData->outputProp == NULL) {
                CHKmalloc(pData->outputProp = malloc(sizeof(msgPropDescr_t)));
            }
            CHKiRet(msgPropDescrFill(pData->outputProp, (uchar *)name, strlen(name)));
            free(name);
        } else if (!strcmp(actpblk.descr[i].name, "mode")) {
            char *mode = es_str2cstr(pvals[i].val.d.estr, NULL);
            if (mode == NULL) {
                ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
            }
            if (jsontransformParseModeValue(mode, &pData->mode) != RS_RET_OK) {
                parser_errmsg("mmjsontransform: mode '%s' is invalid; use 'unflatten' or 'flatten'", mode);
                free(mode);
                ABORT_FINALIZE(RS_RET_INVALID_PARAMS);
            }
            free(mode);
        } else if (!strcmp(actpblk.descr[i].name, "overwriteOnConflict")) {
            pData->overwrite = (sbool)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "policy")) {
            char *policyPath = es_str2cstr(pvals[i].val.d.estr, NULL);
            if (policyPath == NULL) {
                ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
            }
            if (policyPath[0] == '\0') {
                free(policyPath);
                parser_errmsg("mmjsontransform: policy path must not be empty");
                ABORT_FINALIZE(RS_RET_CONF_PARAM_INVLD);
            }
            pData->policyPath = policyPath;
        } else if (!strcmp(actpblk.descr[i].name, "policyWatch")) {
            pData->policyWatch = (sbool)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "reportFailures")) {
            pData->reportFailures = (sbool)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "policyWatchDebounce")) {
            char *debounce = es_str2cstr(pvals[i].val.d.estr, NULL);
            if (debounce == NULL) {
                ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
            }
            iRet = jsontransformParseDurationMillis(debounce, &policyWatchDebounceMs);
            free(debounce);
            if (iRet != RS_RET_OK) {
                ABORT_FINALIZE(iRet);
            }
        } else {
            dbgprintf("mmjsontransform: unexpected parameter '%s'\n", actpblk.descr[i].name);
        }
    }

    if (pData->inputProp == NULL || pData->outputProp == NULL) {
        parser_errmsg("mmjsontransform: both 'input' and 'output' parameters are required");
        ABORT_FINALIZE(RS_RET_MISSING_CNFPARAMS);
    }
    /* Without overwriteOnConflict the output must not exist yet, and that
     * check is not made with the store: workers sharing a $/ output could
     * all find it missing. With it, the output is replaced in one store. */
    if (pData->outputProp->id == PROP_GLOBAL_VAR && !pData->overwrite) {
        parser_errmsg(
            "mmjsontransform: output '$%s' is a global variable, which is only supported with "
            "overwriteOnConflict=\"on\"",
            pData->outputProp->name);
        ABORT_FINALIZE(RS_RET_INVALID_VAR);
    }
    if (pData->overwrite && jsontransformEndsWithSubscript((char *)pData->outputProp->name)) {
        parser_errmsg(
            "mmjsontransform: output '$%s' is an array element, which is not supported with "
            "overwriteOnConflict=\"on\"",
            pData->outputProp->name);
        ABORT_FINALIZE(RS_RET_INVALID_VAR);
    }
    pData->inPlace = pData->overwrite && !strcmp((char *)pData->inputProp->name, (char *)pData->outputProp->name);

    if (pData->policyPath != NULL) {
        CHKiRet(jsontransformLoadPolicy(pData, pData->policyPath));
    }
    pData->policyWatchDebounceMs = policyWatchDebounceMs;
    if (pData->policyWatch && pData->policyPath != NULL) {
        rswatch_desc_t watchDesc;

        watchDesc.id = "mmjsontransform";
        watchDesc.path = pData->policyPath;
        watchDesc.debounce_ms = pData->policyWatchDebounceMs;
        watchDesc.cb = jsontransformPolicyWatchCb;
        watchDesc.ctx = pData;

        rsRetVal watchRet = rswatchRegister(&watchDesc, &pData->policyWatchHandle);
        if (watchRet != RS_RET_OK) {
            LogMsg(0, watchRet, LOG_WARNING,
                   "mmjsontransform: policyWatch requested for '%s' but automatic reload unavailable; using HUP-only"
                   " reload",
                   pData->policyPath);
        }
    } else if (pData->policyWatch && pData->policyPath == NULL) {
        LogMsg(0, RS_RET_OK, LOG_WARNING,
               "mmjsontransform: policyWatch enabled but no policy file is configured; using HUP-only reload");
    }

    CODE_STD_FINALIZERnewActInst;
    cnfparamvalsDestruct(pvals, &actpblk);
ENDnewActInst

/* A message that cannot be transformed: log why, unless reportFailures is
 * off, then only show it in the debug output. */
#define jsontransformReportFailure(pData, errCode, fmt, ...) \
    do {                                                     \
        if ((pData)->reportFailures) {                       \
            LogError(0, (errCode), fmt, __VA_ARGS__);        \
        } else {                                             \
            DBGPRINTF(fmt "\n", __VA_ARGS__);                \
        }                                                    \
    } while (0)

/* what jsontransformApply() needs, also when called by msgRewriteJSON() */
typedef struct jsontransformApplyCtx {
    instanceData *pData;
    jsontransformConflict_t conflict;
} jsontransformApplyCtx_t;

/* Transform input into *out. In place, msgRewriteJSON() calls it under the
 * mutex of the property tree: errors are only recorded, doAction logs them. */
static rsRetVal jsontransformApply(struct json_object *input, struct json_object **out, void *ctx) {
    jsontransformApplyCtx_t *const applyCtx = (jsontransformApplyCtx_t *)ctx;
    instanceData *const pData = applyCtx->pData;
    struct json_object *activeInput = input;
    struct json_object *policyAdjusted = NULL;
    struct json_object *rewritten = NULL;
    mmjsontransformMode_t effectiveMode = pData->mode;
    rsRetVal localRet;
    DEFiRet;

    if (!json_object_is_type(input, json_type_object)) {
        CHKiRet(jsontransformConflictSet(&applyCtx->conflict, "input '$%s' does not reference a JSON object",
                                         pData->inputProp->name));
        ABORT_FINALIZE(RS_RET_INVLD_PROP);
    }

    if (pData->policyPath != NULL) {
        pthread_mutex_lock(&pData->policyLock);
        localRet = jsontransformApplyPolicyRules(activeInput, &policyAdjusted, pData, &applyCtx->conflict, NULL);
        if (localRet == RS_RET_OK && pData->hasPolicyMode) {
            effectiveMode = pData->policyMode;
        }
        pthread_mutex_unlock(&pData->policyLock);
        CHKiRet(localRet);
        activeInput = policyAdjusted;
    }

    if (effectiveMode == MMJSONTRANSFORM_MODE_UNFLATTEN) {
        CHKiRet(jsontransformRewriteObject(activeInput, &rewritten, &applyCtx->conflict, NULL));
    } else {
        CHKiRet(jsontransformFlattenObject(activeInput, &rewritten, &applyCtx->conflict));
    }
    if (applyCtx->conflict.occurred) {
        ABORT_FINALIZE(RS_RET_INVLD_SETOP);
    }
    *out = rewritten;
    rewritten = NULL;

finalize_it:
    if (policyAdjusted != NULL) json_object_put(policyAdjusted);
    if (rewritten != NULL) json_object_put(rewritten);
    RETiRet;
}

BEGINdoAction_NoStrings
    smsg_t **ppMsg = (smsg_t **)pMsgData;
    smsg_t *pMsg = ppMsg[0];
    instanceData *pData = pWrkrData->pData;
    struct json_object *input = NULL;
    struct json_object *rewritten = NULL;
    jsontransformApplyCtx_t applyCtx = {pData, {0, NULL, pData->overwrite}};
    rsRetVal localRet;
    int bReported = 0;
    int bSuccess = 0;
    CODESTARTdoAction;

    if (pData->inPlace) {
        localRet = msgRewriteJSON(pMsg, pData->inputProp, jsontransformApply, &applyCtx);
        if (localRet != RS_RET_NOT_FOUND) {
            CHKiRet(localRet);
            bSuccess = 1;
        }
        FINALIZE;
    }

    localRet = msgGetJSONPropJSON(pMsg, pData->inputProp, &input);
    if (localRet == RS_RET_NOT_FOUND) {
        FINALIZE;
    } else if (localRet != RS_RET_OK) {
        ABORT_FINALIZE(localRet);
    }

    /* without overwriteOnConflict the output must not exist; a missing
     * parent (RS_RET_JNAME_INVALID) also means a missing output:
     * msgAddJSON() creates the parent */
    if (!pData->overwrite) {
        localRet = msgCheckVarExists(pMsg, pData->outputProp);
        if (localRet == RS_RET_OK) {
            jsontransformReportFailure(pData, RS_RET_INVLD_SETOP, "mmjsontransform: output '$%s' already exists",
                                       pData->outputProp->name);
            bReported = 1;
            ABORT_FINALIZE(RS_RET_INVLD_SETOP);
        } else if (localRet != RS_RET_NOT_FOUND && localRet != RS_RET_JNAME_INVALID) {
            ABORT_FINALIZE(localRet);
        }
    }

    CHKiRet(jsontransformApply(input, &rewritten, &applyCtx));
    /* the result shares values with this private copy: drop it first, so that
     * the stored result is their only owner, also in $/ */
    json_object_put(input);
    input = NULL;

    struct json_object *const toAdd = rewritten;
    rewritten = NULL;
    localRet = msgAddJSON(pMsg, pData->outputProp->name, toAdd, pData->overwrite, 0);
    if (localRet == RS_RET_INVLD_SETOP) {
        jsontransformReportFailure(pData, RS_RET_INVLD_SETOP,
                                   "mmjsontransform: output '$%s' cannot be stored, a parent is not an object",
                                   pData->outputProp->name);
        bReported = 1;
    }
    CHKiRet(localRet);
    bSuccess = 1;

finalize_it:
    MsgSetParseSuccess(pMsg, bSuccess);
    if (applyCtx.conflict.occurred) {
        if (applyCtx.conflict.detail != NULL) {
            jsontransformReportFailure(pData, iRet, "mmjsontransform: %s", applyCtx.conflict.detail);
        } else {
            jsontransformReportFailure(pData, iRet, "mmjsontransform: JSON hierarchy conflict while processing '$%s'",
                                       pData->inputProp->name);
        }
        bReported = 1;
    }
    if (input != NULL) json_object_put(input);
    if (rewritten != NULL) json_object_put(rewritten);
    jsontransformConflictCleanup(&applyCtx.conflict);
    /* An error would put the action in the datafail state, where it stays
     * on this worker: leave the message as it is, whatever happened, an out
     * of memory included, as mmnormalize does. An error not reported yet
     * is logged here. */
    if (iRet != RS_RET_OK) {
        if (!bReported) {
            LogError(0, iRet, "mmjsontransform: message not transformed, unexpected error");
        }
        iRet = RS_RET_OK;
    }
ENDdoAction

static void jsontransformFreePolicy(instanceData *pData) {
    size_t i;

    pData->hasPolicyMode = 0;
    pData->policyMode = MMJSONTRANSFORM_MODE_UNFLATTEN;

    for (i = 0; i < pData->nDropKeys; ++i) {
        free(pData->dropKeys[i]);
    }
    free(pData->dropKeys);
    pData->dropKeys = NULL;
    pData->nDropKeys = 0;
    if (pData->dropKeySet != NULL) json_object_put(pData->dropKeySet);
    pData->dropKeySet = NULL;

    for (i = 0; i < pData->nRenameRules; ++i) {
        free(pData->renameRules[i].from);
        free(pData->renameRules[i].to);
    }
    free(pData->renameRules);
    pData->renameRules = NULL;
    pData->nRenameRules = 0;
    if (pData->renameMap != NULL) json_object_put(pData->renameMap);
    pData->renameMap = NULL;
}

static rsRetVal jsontransformParseModeValue(const char *mode, mmjsontransformMode_t *outMode) {
    if (mode == NULL || mode[0] == '\0' || strcasecmp(mode, "unflatten") == 0) {
        *outMode = MMJSONTRANSFORM_MODE_UNFLATTEN;
        return RS_RET_OK;
    }

    if (strcasecmp(mode, "flatten") == 0) {
        *outMode = MMJSONTRANSFORM_MODE_FLATTEN;
        return RS_RET_OK;
    }

    return RS_RET_INVALID_PARAMS;
}

static rsRetVal jsontransformParseDurationMillis(const char *value, unsigned int *out) {
    char *end = NULL;
    unsigned long val;
    unsigned long long multiplier = 1000ULL;
    unsigned long long total;
    DEFiRet;

    if (value == NULL || out == NULL) {
        ABORT_FINALIZE(RS_RET_PARAM_ERROR);
    }
    while (isspace((unsigned char)*value)) value++;
    if (*value == '-') {
        ABORT_FINALIZE(RS_RET_CONF_PARAM_INVLD);
    }

    errno = 0;
    val = strtoul(value, &end, 10);
    if (errno != 0 || end == value) {
        ABORT_FINALIZE(RS_RET_CONF_PARAM_INVLD);
    }
    while (isspace((unsigned char)*end)) end++;
    if (*end == '\0' || !strcmp(end, "s")) {
        multiplier = 1000ULL;
    } else if (!strcmp(end, "ms")) {
        multiplier = 1ULL;
    } else if (!strcmp(end, "m")) {
        multiplier = 60ULL * 1000ULL;
    } else if (!strcmp(end, "h")) {
        multiplier = 60ULL * 60ULL * 1000ULL;
    } else {
        ABORT_FINALIZE(RS_RET_CONF_PARAM_INVLD);
    }

    if ((unsigned long long)val > ((unsigned long long)UINT_MAX / multiplier)) {
        ABORT_FINALIZE(RS_RET_CONF_PARAM_INVLD);
    }

    total = (unsigned long long)val * multiplier;
    if (total > UINT_MAX) {
        ABORT_FINALIZE(RS_RET_CONF_PARAM_INVLD);
    }

    *out = (unsigned int)total;
finalize_it:
    RETiRet;
}

static rsRetVal jsontransformLoadPolicy(instanceData *pData, const char *policyPath) {
#ifndef HAVE_LIBYAML
    LogError(0, RS_RET_CONF_PARAM_INVLD,
             "mmjsontransform: policy '%s' configured but rsyslog was built without libyaml support", policyPath);
    return RS_RET_CONF_PARAM_INVLD;
#else
    FILE *fh = NULL;
    yaml_parser_t parser;
    yaml_event_t event;
    sbool parserInitialized = 0;
    sbool eventInitialized = 0;
    char *currentKey = NULL;
    sbool inMap = 0;
    sbool inMapRename = 0;
    sbool inMapDrop = 0;
    sbool newHasPolicyMode = 0;
    mmjsontransformMode_t newPolicyMode = MMJSONTRANSFORM_MODE_UNFLATTEN;
    sbool renameExpectValue = 0;
    char *renameFrom = NULL;
    char **newDropKeys = NULL;
    size_t nNewDropKeys = 0;
    renameRule_t *newRenameRules = NULL;
    size_t nNewRenameRules = 0;
    struct json_object *newDropKeySet = NULL;
    struct json_object *newRenameMap = NULL;
    struct stat st;
    size_t i;
    DEFiRet;

    fh = fopen(policyPath, "r");
    if (fh == NULL) {
        LogError(errno, RS_RET_IO_ERROR, "mmjsontransform: unable to open policy file '%s'", policyPath);
        ABORT_FINALIZE(RS_RET_IO_ERROR);
    }
    if (!yaml_parser_initialize(&parser)) {
        LogError(0, RS_RET_INTERNAL_ERROR, "mmjsontransform: failed to initialize YAML parser");
        ABORT_FINALIZE(RS_RET_INTERNAL_ERROR);
    }
    parserInitialized = 1;
    yaml_parser_set_input_file(&parser, fh);

    while (yaml_parser_parse(&parser, &event)) {
        eventInitialized = 1;
        if (event.type == YAML_MAPPING_START_EVENT) {
            if (currentKey != NULL && !strcmp(currentKey, "map")) {
                inMap = 1;
                free(currentKey);
                currentKey = NULL;
            } else if (inMap && currentKey != NULL && !strcmp(currentKey, "rename")) {
                inMapRename = 1;
                free(currentKey);
                currentKey = NULL;
            }
        } else if (event.type == YAML_SEQUENCE_START_EVENT) {
            if (inMap && currentKey != NULL && !strcmp(currentKey, "drop")) {
                inMapDrop = 1;
                free(currentKey);
                currentKey = NULL;
            }
        } else if (event.type == YAML_MAPPING_END_EVENT) {
            if (inMapRename) {
                inMapRename = 0;
            } else if (inMap) {
                inMap = 0;
            }
        } else if (event.type == YAML_SEQUENCE_END_EVENT) {
            if (inMapDrop) {
                inMapDrop = 0;
            }
        } else if (event.type == YAML_SCALAR_EVENT) {
            const char *scalar = (const char *)event.data.scalar.value;
            if (inMapRename) {
                if (!renameExpectValue) {
                    free(renameFrom);
                    CHKmalloc(renameFrom = strdup(scalar));
                    renameExpectValue = 1;
                } else {
                    const size_t idx = nNewRenameRules;
                    void *tmp = realloc(newRenameRules, (idx + 1) * sizeof(*newRenameRules));
                    if (tmp == NULL) ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
                    newRenameRules = tmp;
                    CHKmalloc(newRenameRules[idx].from = strdup(renameFrom));
                    newRenameRules[idx].to = strdup(scalar);
                    if (newRenameRules[idx].to == NULL) {
                        free(newRenameRules[idx].from);
                        newRenameRules[idx].from = NULL;
                        ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
                    }
                    nNewRenameRules++;
                    renameExpectValue = 0;
                }
            } else if (inMapDrop) {
                const size_t idx = nNewDropKeys;
                void *tmp = realloc(newDropKeys, (idx + 1) * sizeof(*newDropKeys));
                if (tmp == NULL) ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
                newDropKeys = tmp;
                CHKmalloc(newDropKeys[idx] = strdup(scalar));
                nNewDropKeys++;
            } else if (currentKey != NULL && !strcmp(currentKey, "mode")) {
                if (jsontransformParseModeValue(scalar, &newPolicyMode) != RS_RET_OK) {
                    LogError(0, RS_RET_CONF_PARAM_INVLD,
                             "mmjsontransform: policy file '%s' has invalid mode '%s'; "
                             "use 'unflatten' or 'flatten'",
                             policyPath, scalar);
                    ABORT_FINALIZE(RS_RET_CONF_PARAM_INVLD);
                }
                newHasPolicyMode = 1;
                free(currentKey);
                currentKey = NULL;
            } else {
                free(currentKey);
                currentKey = strdup(scalar);
                if (currentKey == NULL) ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
            }
        }

        if (event.type == YAML_STREAM_END_EVENT) {
            yaml_event_delete(&event);
            eventInitialized = 0;
            break;
        }
        yaml_event_delete(&event);
        eventInitialized = 0;
    }

    if (renameExpectValue) {
        LogError(0, RS_RET_CONF_PARAM_INVLD, "mmjsontransform: policy file '%s' contains incomplete rename mapping",
                 policyPath);
        ABORT_FINALIZE(RS_RET_CONF_PARAM_INVLD);
    }

    if (stat(policyPath, &st) == 0) {
        pData->policyMtime = st.st_mtime;
    }

    newDropKeySet = json_object_new_object();
    if (newDropKeySet == NULL) ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
    for (i = 0; i < nNewDropKeys; ++i) {
        struct json_object *existing = NULL;
        if (!json_object_object_get_ex(newDropKeySet, newDropKeys[i], &existing)) {
            struct json_object *marker = json_object_new_boolean(1);
            if (marker == NULL) ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
            json_object_object_add(newDropKeySet, newDropKeys[i], marker);
        }
    }

    newRenameMap = json_object_new_object();
    if (newRenameMap == NULL) ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
    for (i = 0; i < nNewRenameRules; ++i) {
        struct json_object *existing = NULL;
        if (!json_object_object_get_ex(newRenameMap, newRenameRules[i].from, &existing)) {
            struct json_object *mapped = json_object_new_string(newRenameRules[i].to);
            if (mapped == NULL) ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
            json_object_object_add(newRenameMap, newRenameRules[i].from, mapped);
        }
    }

    jsontransformFreePolicy(pData);
    pData->hasPolicyMode = newHasPolicyMode;
    pData->policyMode = newPolicyMode;
    pData->dropKeys = newDropKeys;
    pData->nDropKeys = nNewDropKeys;
    pData->dropKeySet = newDropKeySet;
    pData->renameRules = newRenameRules;
    pData->nRenameRules = nNewRenameRules;
    pData->renameMap = newRenameMap;
    newDropKeys = NULL;
    nNewDropKeys = 0;
    newDropKeySet = NULL;
    newRenameRules = NULL;
    nNewRenameRules = 0;
    newRenameMap = NULL;

finalize_it:
    if (eventInitialized) yaml_event_delete(&event);
    free(renameFrom);
    free(currentKey);
    if (parserInitialized) yaml_parser_delete(&parser);
    if (fh != NULL) fclose(fh);
    if (newDropKeySet != NULL) json_object_put(newDropKeySet);
    if (newRenameMap != NULL) json_object_put(newRenameMap);
    if (iRet != RS_RET_OK) {
        for (i = 0; i < nNewDropKeys; ++i) free(newDropKeys[i]);
        free(newDropKeys);
        for (i = 0; i < nNewRenameRules; ++i) {
            free(newRenameRules[i].from);
            free(newRenameRules[i].to);
        }
        free(newRenameRules);
    }
    RETiRet;
#endif
}

static rsRetVal jsontransformMaybeReloadPolicy(instanceData *pData, const char *trigger) {
    struct stat st;
    rsRetVal localRet;

    if (pData->policyPath == NULL) {
        return RS_RET_OK;
    }

    if (stat(pData->policyPath, &st) != 0) {
        LogError(errno, RS_RET_IO_ERROR, "mmjsontransform: could not stat policy file '%s' during %s reload",
                 pData->policyPath, trigger);
        return RS_RET_OK;
    }

    if (trigger == NULL || strcmp(trigger, "watch") != 0) {
        if (pData->policyMtime != 0 && st.st_mtime <= pData->policyMtime) {
            return RS_RET_OK;
        }
    }

    localRet = jsontransformLoadPolicy(pData, pData->policyPath);
    if (localRet == RS_RET_OK) {
        DBGPRINTF("mmjsontransform: reloaded policy file '%s'\n", pData->policyPath);
    } else {
        LogError(0, localRet, "mmjsontransform: failed to reload policy file '%s' during %s, keeping previous policy",
                 pData->policyPath, trigger);
    }
    return RS_RET_OK;
}

static rsRetVal jsontransformReloadPolicy(instanceData *pData, const char *trigger) {
    if (pData == NULL || pData->policyPath == NULL) {
        return RS_RET_OK;
    }

    pthread_mutex_lock(&pData->policyLock);
    (void)jsontransformMaybeReloadPolicy(pData, trigger);
    pthread_mutex_unlock(&pData->policyLock);
    return RS_RET_OK;
}

static void jsontransformPolicyWatchCb(void *ctx, const char *trigger) {
    jsontransformReloadPolicy((instanceData *)ctx, trigger);
}

static rsRetVal jsontransformApplyPolicyRules(struct json_object *src,
                                              struct json_object **out,
                                              const instanceData *pData,
                                              jsontransformConflict_t *conflict,
                                              const char *contextPath) {
    struct json_object *dest = NULL;
    struct json_object_iterator it;
    struct json_object_iterator end;
    DEFiRet;

    if (!json_object_is_type(src, json_type_object)) {
        *out = json_object_get(src);
        FINALIZE;
    }

    dest = json_object_new_object();
    if (dest == NULL) {
        ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
    }

    it = json_object_iter_begin(src);
    end = json_object_iter_end(src);
    while (!json_object_iter_equal(&it, &end)) {
        const char *key = json_object_iter_peek_name(&it);
        struct json_object *value = json_object_iter_peek_value(&it);
        struct json_object *rewrittenValue = NULL;
        char *fullKey = NULL;
        const char *targetKey = key;
        struct json_object *lookupValue = NULL;
        sbool drop = 0;

        iRet = jsontransformBuildPath(&fullKey, contextPath, key);
        if (iRet != RS_RET_OK) {
            goto loop_finalize;
        }
        if (pData->dropKeySet != NULL && json_object_object_get_ex(pData->dropKeySet, fullKey, &lookupValue)) {
            drop = 1;
        }
        if (!drop) {
            if (pData->renameMap != NULL && json_object_object_get_ex(pData->renameMap, fullKey, &lookupValue) &&
                json_object_is_type(lookupValue, json_type_string)) {
                targetKey = jsontransformTargetInContext(json_object_get_string(lookupValue), contextPath);
            }

            if (json_object_is_type(value, json_type_object)) {
                iRet = jsontransformApplyPolicyRules(value, &rewrittenValue, pData, conflict, fullKey);
                if (iRet != RS_RET_OK) {
                    goto loop_finalize;
                }
            } else {
                rewrittenValue = json_object_get(value);
            }
            jsontransformConflict_t insertConflict = {0, NULL, jsontransformOverwrite(conflict)};
            iRet = jsontransformInsertDotted(dest, targetKey, rewrittenValue, &insertConflict);
            rewrittenValue = NULL;
            if (iRet != RS_RET_OK) {
                jsontransformConflictCleanup(&insertConflict);
                goto loop_finalize;
            }
            if (insertConflict.occurred) {
                if (conflict != NULL && !conflict->occurred) {
                    conflict->occurred = 1;
                    conflict->detail = insertConflict.detail;
                    insertConflict.detail = NULL;
                }
                jsontransformConflictCleanup(&insertConflict);
            } else {
                rewrittenValue = NULL;
            }
        }

    loop_finalize:
        if (rewrittenValue != NULL) json_object_put(rewrittenValue);
        free(fullKey);
        if (iRet != RS_RET_OK) {
            goto finalize_it;
        }
        json_object_iter_next(&it);
    }

    *out = dest;
    dest = NULL;

finalize_it:
    if (dest != NULL) json_object_put(dest);
    RETiRet;
}

NO_LEGACY_CONF_parseSelectorAct

    BEGINmodExit CODESTARTmodExit;
ENDmodExit

BEGINqueryEtryPt
    CODESTARTqueryEtryPt;
    CODEqueryEtryPt_STD_OMOD_QUERIES;
    CODEqueryEtryPt_STD_OMOD8_QUERIES;
    CODEqueryEtryPt_STD_CONF2_OMOD_QUERIES;
    CODEqueryEtryPt_doHUP CODEqueryEtryPt_STD_CONF2_QUERIES;
ENDqueryEtryPt

BEGINmodInit()
    CODESTARTmodInit;
    *ipIFVersProvided = CURR_MOD_IF_VERSION;
    CODEmodInit_QueryRegCFSLineHdlr
ENDmodInit

/** \copydoc jsontransformInsertDotted */
static rsRetVal jsontransformInsertDotted(struct json_object *dest,
                                          const char *path,
                                          struct json_object *value,
                                          jsontransformConflict_t *conflict) {
    const char *segStart = path;
    const char *ptr = path;
    struct json_object *current = dest;
    char *segment = NULL;
    char *leaf = NULL;
    sbool valueOwned = 1;
    DEFiRet;

    while (*ptr != '\0') {
        if (*ptr == '.') {
            if (ptr == segStart) {
                CHKiRet(jsontransformConflictSet(conflict, "dotted path '%s' contains an empty segment", path));
                goto finalize_it;
            }
            const size_t segLen = (size_t)(ptr - segStart);
            segment = strndup(segStart, segLen);
            if (segment == NULL) {
                ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
            }
            struct json_object *child;
            if (json_object_object_get_ex(current, segment, &child) &&
                (json_object_is_type(child, json_type_object) || !jsontransformOverwrite(conflict))) {
                if (!json_object_is_type(child, json_type_object)) {
                    CHKiRet(jsontransformConflictSet(
                        conflict, "dotted path '%s' collides with existing non-object value at '%s'", path, segment));
                    goto finalize_it;
                }
                free(segment);
                segment = NULL;
            } else {
                /* missing, or a non-object value replaced */
                child = json_object_new_object();
                if (child == NULL) {
                    free(segment);
                    segment = NULL;
                    ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
                }
                json_object_object_add(current, segment, child);
                free(segment);
                segment = NULL;
            }
            current = child;
            ++ptr;
            segStart = ptr;
            continue;
        }
        ++ptr;
    }

    if (*segStart == '\0') {
        CHKiRet(jsontransformConflictSet(conflict, "dotted path '%s' ends with an empty segment", path));
        goto finalize_it;
    }

    leaf = strdup(segStart);
    if (leaf == NULL) {
        ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
    }
    struct json_object *existing;
    if (json_object_object_get_ex(current, leaf, &existing)) {
        if (json_object_is_type(existing, json_type_object) && json_object_is_type(value, json_type_object)) {
            CHKiRet(jsontransformMergeObjects(existing, value, conflict, path));
            json_object_put(value);
            valueOwned = 0;
            goto finalize_it;
        }
        if (!jsontransformOverwrite(conflict)) {
            CHKiRet(
                jsontransformConflictSet(conflict, "dotted path '%s' collides with existing non-object value", path));
            goto finalize_it;
        }
    }
    json_object_object_add(current, leaf, value);
    valueOwned = 0;
    free(leaf);
    leaf = NULL;

finalize_it:
    if (valueOwned) json_object_put(value);
    free(segment);
    free(leaf);
    RETiRet;
}

/** \copydoc jsontransformRewriteArray */
static rsRetVal jsontransformRewriteArray(struct json_object *src,
                                          struct json_object **out,
                                          jsontransformConflict_t *conflict,
                                          const char *contextPath) {
    struct json_object *dest = NULL;
    struct json_object *elem = NULL;
    char *elementContext = NULL;
    int i;
    DEFiRet;

    dest = json_object_new_array();
    if (dest == NULL) {
        ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
    }

    for (i = 0; i < json_object_array_length(src); ++i) {
        if (contextPath != NULL) {
            if (asprintf(&elementContext, "%s[%d]", contextPath, i) == -1) {
                elementContext = NULL;
                ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
            }
        } else {
            if (asprintf(&elementContext, "[%d]", i) == -1) {
                elementContext = NULL;
                ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
            }
        }
        CHKiRet(jsontransformRewriteValue(json_object_array_get_idx(src, i), &elem, conflict, elementContext));
        if (conflict != NULL && conflict->occurred) {
            goto conflict;
        }
        if (json_object_array_add(dest, elem) != 0) {
            json_object_put(elem);
            elem = NULL;
            ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
        }
        elem = NULL;
        free(elementContext);
        elementContext = NULL;
    }

    *out = dest;
    dest = NULL;
    goto finalize_it;

conflict:
    if (elementContext != NULL) {
        free(elementContext);
        elementContext = NULL;
    }
    if (elem != NULL) {
        json_object_put(elem);
        elem = NULL;
    }

finalize_it:
    if (dest != NULL) json_object_put(dest);
    RETiRet;
}

/** \copydoc jsontransformRewriteObject */
static rsRetVal jsontransformRewriteObject(struct json_object *src,
                                           struct json_object **out,
                                           jsontransformConflict_t *conflict,
                                           const char *contextPath) {
    struct json_object *dest = NULL;
    struct json_object *child = NULL;
    char *valueContext = NULL;
    DEFiRet;

    dest = json_object_new_object();
    if (dest == NULL) {
        ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
    }

    struct json_object_iterator it = json_object_iter_begin(src);
    struct json_object_iterator itEnd = json_object_iter_end(src);

    for (; !json_object_iter_equal(&it, &itEnd); json_object_iter_next(&it)) {
        const char *key = json_object_iter_peek_name(&it);
        struct json_object *value = json_object_iter_peek_value(&it);

        if (strchr(key, '.') != NULL) {
            valueContext = strdup(key);
            if (valueContext == NULL) {
                ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
            }
        } else {
            CHKiRet(jsontransformBuildPath(&valueContext, contextPath, key));
        }

        CHKiRet(jsontransformRewriteValue(value, &child, conflict, valueContext));
        if (conflict != NULL && conflict->occurred) {
            goto conflict;
        }
        if (strchr(key, '.') != NULL) {
            iRet = jsontransformInsertDotted(dest, key, child, conflict);
            child = NULL;
            if (iRet != RS_RET_OK) goto conflict;
            if (conflict != NULL && conflict->occurred) goto conflict;
            free(valueContext);
            valueContext = NULL;
        } else {
            struct json_object *existing;
            if (json_object_object_get_ex(dest, key, &existing)) {
                if (json_object_is_type(existing, json_type_object) && json_object_is_type(child, json_type_object)) {
                    CHKiRet(jsontransformMergeObjects(existing, child, conflict, valueContext));
                    if (conflict != NULL && conflict->occurred) goto conflict;
                    json_object_put(child);
                    child = NULL;
                    free(valueContext);
                    valueContext = NULL;
                    continue;
                }
                if (!jsontransformOverwrite(conflict)) {
                    CHKiRet(jsontransformConflictSet(conflict, "object key '%s' collides with an incompatible value",
                                                     valueContext != NULL ? valueContext : key));
                    goto conflict;
                }
            }
            char *dupKey = strdup(key);
            if (dupKey == NULL) {
                ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
            }
            json_object_object_add(dest, dupKey, child);
            free(dupKey);
            child = NULL;
            free(valueContext);
            valueContext = NULL;
        }
    }

    *out = dest;
    dest = NULL;
    goto finalize_it;

conflict:
    if (child != NULL) {
        json_object_put(child);
        child = NULL;
    }
    if (valueContext != NULL) {
        free(valueContext);
        valueContext = NULL;
    }

finalize_it:
    if (dest != NULL) json_object_put(dest);
    RETiRet;
}

/** \copydoc jsontransformMergeObjects */
static rsRetVal jsontransformMergeObjects(struct json_object *dest,
                                          struct json_object *source,
                                          jsontransformConflict_t *conflict,
                                          const char *contextPath) {
    struct json_object_iterator it = json_object_iter_begin(source);
    struct json_object_iterator itEnd = json_object_iter_end(source);
    char *childPath = NULL;
    DEFiRet;

    for (; !json_object_iter_equal(&it, &itEnd); json_object_iter_next(&it)) {
        const char *name = json_object_iter_peek_name(&it);
        struct json_object *value = json_object_iter_peek_value(&it);
        struct json_object *existing;

        CHKiRet(jsontransformBuildPath(&childPath, contextPath, name));
        if (json_object_object_get_ex(dest, name, &existing)) {
            if (json_object_is_type(existing, json_type_object) && json_object_is_type(value, json_type_object)) {
                CHKiRet(jsontransformMergeObjects(existing, value, conflict, childPath));
                if (conflict != NULL && conflict->occurred) goto finalize_it;
                free(childPath);
                childPath = NULL;
                continue;
            }
            if (jsontransformValuesEqual(existing, value)) {
                free(childPath);
                childPath = NULL;
                continue;
            }
            if (!jsontransformOverwrite(conflict)) {
                CHKiRet(jsontransformConflictSet(conflict, "object key '%s' collides with an incompatible value",
                                                 childPath != NULL ? childPath : name));
                goto finalize_it;
            }
        }
        char *dupKey = strdup(name);
        if (dupKey == NULL) {
            ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
        }
        json_object_object_add(dest, dupKey, json_object_get(value));
        free(dupKey);
        free(childPath);
        childPath = NULL;
    }

finalize_it:
    if (childPath != NULL) {
        free(childPath);
        childPath = NULL;
    }
    RETiRet;
}

/** \copydoc jsontransformRewriteValue */
static rsRetVal jsontransformRewriteValue(struct json_object *value,
                                          struct json_object **out,
                                          jsontransformConflict_t *conflict,
                                          const char *contextPath) {
    struct json_object *result = NULL;
    enum json_type type;
    DEFiRet;

    type = json_object_get_type(value);
    if (type == json_type_object) {
        CHKiRet(jsontransformRewriteObject(value, &result, conflict, contextPath));
        if (conflict != NULL && conflict->occurred) goto finalize_it;
    } else if (type == json_type_array) {
        CHKiRet(jsontransformRewriteArray(value, &result, conflict, contextPath));
        if (conflict != NULL && conflict->occurred) goto finalize_it;
    } else {
        result = json_object_get(value);
    }

    *out = result;
    result = NULL;

finalize_it:
    if (result != NULL) json_object_put(result);
    RETiRet;
}

/** \copydoc jsontransformFlattenObject */
static rsRetVal jsontransformFlattenObject(struct json_object *src,
                                           struct json_object **out,
                                           jsontransformConflict_t *conflict) {
    struct json_object *dest = NULL;
    DEFiRet;

    dest = json_object_new_object();
    if (dest == NULL) {
        ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
    }

    CHKiRet(jsontransformFlattenInto(src, dest, NULL, conflict));
    if (conflict != NULL && conflict->occurred) goto finalize_it;

    *out = dest;
    dest = NULL;

finalize_it:
    if (dest != NULL) json_object_put(dest);
    RETiRet;
}

/** \copydoc jsontransformFlattenInto */
static rsRetVal jsontransformFlattenInto(struct json_object *src,
                                         struct json_object *dest,
                                         const char *prefix,
                                         jsontransformConflict_t *conflict) {
    struct json_object_iterator it = json_object_iter_begin(src);
    struct json_object_iterator itEnd = json_object_iter_end(src);
    struct json_object *flattened = NULL;
    char *childPath = NULL;
    DEFiRet;

    for (; !json_object_iter_equal(&it, &itEnd); json_object_iter_next(&it)) {
        const char *name = json_object_iter_peek_name(&it);
        struct json_object *value = json_object_iter_peek_value(&it);

        CHKiRet(jsontransformBuildPath(&childPath, prefix, name));
        if (json_object_is_type(value, json_type_object)) {
            CHKiRet(jsontransformFlattenInto(value, dest, childPath, conflict));
            if (conflict != NULL && conflict->occurred) goto finalize_it;
            free(childPath);
            childPath = NULL;
            continue;
        }

        CHKiRet(jsontransformFlattenValue(value, &flattened, conflict, childPath));
        if (conflict != NULL && conflict->occurred) goto finalize_it;

        struct json_object *existing;
        if (json_object_object_get_ex(dest, childPath, &existing)) {
            if (jsontransformValuesEqual(existing, flattened)) {
                json_object_put(flattened);
                flattened = NULL;
                free(childPath);
                childPath = NULL;
                continue;
            }
            if (!jsontransformOverwrite(conflict)) {
                CHKiRet(jsontransformConflictSet(conflict, "flattened key '%s' collides with an existing value",
                                                 childPath));
                goto finalize_it;
            }
        }

        json_object_object_add(dest, childPath, flattened);
        free(childPath);
        childPath = NULL;
        flattened = NULL;
    }

finalize_it:
    if (flattened != NULL) {
        json_object_put(flattened);
        flattened = NULL;
    }
    if (childPath != NULL) {
        free(childPath);
        childPath = NULL;
    }
    RETiRet;
}

/** \copydoc jsontransformFlattenValue */
static rsRetVal jsontransformFlattenValue(struct json_object *value,
                                          struct json_object **out,
                                          jsontransformConflict_t *conflict,
                                          const char *contextPath) {
    struct json_object *result = NULL;
    enum json_type type;
    DEFiRet;

    type = json_object_get_type(value);
    if (type == json_type_object) {
        result = json_object_new_object();
        if (result == NULL) {
            ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
        }
        CHKiRet(jsontransformFlattenInto(value, result, NULL, conflict));
        if (conflict != NULL && conflict->occurred) goto finalize_it;
    } else if (type == json_type_array) {
        CHKiRet(jsontransformFlattenArray(value, &result, conflict, contextPath));
        if (conflict != NULL && conflict->occurred) goto finalize_it;
    } else {
        result = json_object_get(value);
    }

    *out = result;
    result = NULL;

finalize_it:
    if (result != NULL) json_object_put(result);
    RETiRet;
}

/** \copydoc jsontransformFlattenArray */
static rsRetVal jsontransformFlattenArray(struct json_object *src,
                                          struct json_object **out,
                                          jsontransformConflict_t *conflict,
                                          const char *contextPath) {
    struct json_object *dest = NULL;
    struct json_object *elem = NULL;
    char *elementContext = NULL;
    int i;
    DEFiRet;

    dest = json_object_new_array();
    if (dest == NULL) {
        ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
    }

    for (i = 0; i < json_object_array_length(src); ++i) {
        if (contextPath != NULL) {
            if (asprintf(&elementContext, "%s[%d]", contextPath, i) == -1) {
                elementContext = NULL;
                ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
            }
        } else {
            if (asprintf(&elementContext, "[%d]", i) == -1) {
                elementContext = NULL;
                ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
            }
        }
        CHKiRet(jsontransformFlattenValue(json_object_array_get_idx(src, i), &elem, conflict, elementContext));
        if (conflict != NULL && conflict->occurred) {
            goto conflict;
        }
        if (json_object_array_add(dest, elem) != 0) {
            json_object_put(elem);
            elem = NULL;
            ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
        }
        elem = NULL;
        free(elementContext);
        elementContext = NULL;
    }

    *out = dest;
    dest = NULL;
    goto finalize_it;

conflict:
    if (elementContext != NULL) {
        free(elementContext);
        elementContext = NULL;
    }
    if (elem != NULL) {
        json_object_put(elem);
        elem = NULL;
    }

finalize_it:
    if (dest != NULL) json_object_put(dest);
    RETiRet;
}

/** \copydoc jsontransformConflictSet */
static rsRetVal jsontransformConflictSet(jsontransformConflict_t *conflict, const char *fmt, ...) {
    va_list ap;
    char *detail = NULL;

    if (conflict == NULL) {
        return RS_RET_OK;
    }
    if (conflict->occurred) {
        return RS_RET_OK;
    }

    conflict->occurred = 1;
    if (fmt == NULL) {
        conflict->detail = NULL;
        return RS_RET_OK;
    }

    va_start(ap, fmt);
    if (vasprintf(&detail, fmt, ap) == -1) {
        va_end(ap);
        conflict->detail = NULL;
        return RS_RET_OUT_OF_MEMORY;
    }
    va_end(ap);

    conflict->detail = detail;
    return RS_RET_OK;
}

/** \copydoc jsontransformConflictCleanup */
static void jsontransformConflictCleanup(jsontransformConflict_t *conflict) {
    if (conflict == NULL) {
        return;
    }
    if (conflict->detail != NULL) {
        free(conflict->detail);
        conflict->detail = NULL;
    }
    conflict->occurred = 0;
}

/** \copydoc jsontransformBuildPath */
static rsRetVal jsontransformBuildPath(char **out, const char *prefix, const char *segment) {
    if (out == NULL) {
        return RS_RET_OK;
    }
    if (*out != NULL) {
        free(*out);
        *out = NULL;
    }
    if (segment == NULL) {
        return RS_RET_OK;
    }
    if (prefix == NULL || prefix[0] == '\0') {
        *out = strdup(segment);
        if (*out == NULL) {
            return RS_RET_OUT_OF_MEMORY;
        }
    } else {
        if (asprintf(out, "%s.%s", prefix, segment) == -1) {
            *out = NULL;
            return RS_RET_OUT_OF_MEMORY;
        }
    }
    return RS_RET_OK;
}

static const char *jsontransformTargetInContext(const char *target, const char *contextPath) {
    const size_t prefixLen = contextPath == NULL ? 0 : strlen(contextPath);

    if (contextPath == NULL || prefixLen == 0) {
        return target;
    }

    if (strncmp(target, contextPath, prefixLen) == 0 && target[prefixLen] == '.') {
        return target + prefixLen + 1;
    }

    return target;
}

/* vi:set ai: */
