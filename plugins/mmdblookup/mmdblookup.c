/* SPDX-License-Identifier: Apache-2.0 */

/* mmdblookup.c
 * Parse ipaddress field of the message into structured data using
 * MaxMindDB.
 *
 * Copyright 2013 Rao Chenlin.
 * Copyright 2017 Rainer Gerhards and Adiscon GmbH.
 *
 * This file is part of rsyslog.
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
#include "rsyslog.h"
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <signal.h>
#include <errno.h>
#include <unistd.h>
#include <stdint.h>
#include <inttypes.h>
#include <pthread.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "conf.h"
#include "syslogd-types.h"
#include "srUtils.h"
#include "template.h"
#include "module-template.h"
#include "errmsg.h"
#include "parserif.h"

#include "maxminddb.h"

#define JSON_IPLOOKUP_NAME "!iplocation"
#define MAX_MMDB_FIELD_DEPTH 16

MODULE_TYPE_OUTPUT;
MODULE_TYPE_NOKEEP;
MODULE_CNFNAME("mmdblookup")

/* Concurrency & Locking
 * ---------------------
 * Each worker owns its MMDB handle. A HUP calls doHUPWrkr() for every
 * worker from the thread that handles the HUP, while the workers keep
 * processing messages. The worker's mmdbMutex protects the handle and
 * mmdb_is_open: doAction() holds it for the whole lookup, including the
 * reopen of a file that a failed HUP left closed, and wrkr_reopen_mmdb()
 * holds it to close and reopen the file. The instance data is set at load
 * and only read afterwards.
 */

DEF_OMOD_STATIC_DATA;

/* field name split on '!' at config load, path[] points into buf;
 * path[0] is NULL when the name has too many components */
typedef struct {
    char *buf;
    const char *path[MAX_MMDB_FIELD_DEPTH + 1];
} fieldPath_t;

/* config variables */
typedef struct _instanceData {
    char *pszKey;
    msgPropDescr_t *keyDescr;
    char *pszMmdbFile;
    struct {
        int nmemb;
        char **name;
        char **varname;
        fieldPath_t *path;
    } fieldList;
    sbool reloadOnHup;
} instanceData;

typedef struct wrkrInstanceData {
    instanceData *pData;
    MMDB_s mmdb;
    pthread_mutex_t mmdbMutex;
    sbool mmdb_mutex_initialized;
    sbool mmdb_is_open;
} wrkrInstanceData_t;

struct modConfData_s {
    /* our overall config object */
    rsconf_t *pConf;
    const char *container;
};

/* modConf ptr to use for the current load process */
static modConfData_t *loadModConf = NULL;
/* modConf ptr to use for the current exec process */
static modConfData_t *runModConf = NULL;


/* module-global parameters */
static struct cnfparamdescr modpdescr[] = {
    {"container", eCmdHdlrGetWord, 0},
};
static struct cnfparamblk modpblk = {CNFPARAMBLK_VERSION, sizeof(modpdescr) / sizeof(struct cnfparamdescr), modpdescr};

/* tables for interfacing with the v6 config system
 * action (instance) parameters */
static struct cnfparamdescr actpdescr[] = {
    {"key", eCmdHdlrGetWord, CNFPARAM_REQUIRED},
    {"mmdbfile", eCmdHdlrGetWord, CNFPARAM_REQUIRED},
    {"fields", eCmdHdlrArray, CNFPARAM_REQUIRED},
    {"reloadonhup", eCmdHdlrBinary, 0},
};
static struct cnfparamblk actpblk = {CNFPARAMBLK_VERSION, sizeof(actpdescr) / sizeof(struct cnfparamdescr), actpdescr};


int open_mmdb(const char *file, MMDB_s *mmdb);
void close_mmdb(MMDB_s *mmdb);


int open_mmdb(const char *file, MMDB_s *mmdb) {
    int status = MMDB_open(file, MMDB_MODE_MMAP, mmdb);
    if (MMDB_SUCCESS != status) {
        dbgprintf("Can't open %s - %s\n", file, MMDB_strerror(status));
        if (MMDB_IO_ERROR == status) {
            dbgprintf("  IO error: %s\n", strerror(errno));
        }
        LogError(0, RS_RET_SUSPENDED, "maxminddb error: cannot open database file");
        return RS_RET_SUSPENDED;
    }

    return RS_RET_OK;
}

void close_mmdb(MMDB_s *mmdb) {
    MMDB_close(mmdb);
}

static rsRetVal wrkr_reopen_mmdb(wrkrInstanceData_t *pWrkrData) {
    DEFiRet;
    pthread_mutex_lock(&pWrkrData->mmdbMutex);
    LogMsg(0, NO_ERRCODE, LOG_INFO, "mmdblookup: reopening MMDB file");
    if (pWrkrData->mmdb_is_open) close_mmdb(&pWrkrData->mmdb);
    pWrkrData->mmdb_is_open = 0;
    CHKiRet(open_mmdb(pWrkrData->pData->pszMmdbFile, &pWrkrData->mmdb));
    pWrkrData->mmdb_is_open = 1;

finalize_it:
    pthread_mutex_unlock(&pWrkrData->mmdbMutex);
    RETiRet;
}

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
    /* the config handed in: the running one at shutdown, or one that was
     * loaded but never activated (config reload) */
    free((void *)pModConf->container);
ENDfreeCnf


BEGINcreateInstance
    CODESTARTcreateInstance;
ENDcreateInstance

BEGINcreateWrkrInstance
    CODESTARTcreateWrkrInstance;
    pWrkrData->mmdb_mutex_initialized = 0;
    pWrkrData->mmdb_is_open = 0;
    CHKiConcCtrl(pthread_mutex_init(&pWrkrData->mmdbMutex, NULL));
    pWrkrData->mmdb_mutex_initialized = 1;
    CHKiRet(open_mmdb(pData->pszMmdbFile, &pWrkrData->mmdb));
    pWrkrData->mmdb_is_open = 1;
finalize_it:
    if (iRet != RS_RET_OK) {
        if (pWrkrData->mmdb_is_open) close_mmdb(&pWrkrData->mmdb);
        if (pWrkrData->mmdb_mutex_initialized) pthread_mutex_destroy(&pWrkrData->mmdbMutex);
        free(pWrkrData);
        pWrkrData = NULL;
    }
ENDcreateWrkrInstance


BEGINisCompatibleWithFeature
    CODESTARTisCompatibleWithFeature;
    if (eFeat == sFEATURERepeatableConfigLoad) iRet = RS_RET_OK;
ENDisCompatibleWithFeature


BEGINfreeInstance
    CODESTARTfreeInstance;
    if (pData->fieldList.name != NULL) {
        for (int i = 0; i < pData->fieldList.nmemb; ++i) {
            free(pData->fieldList.name[i]);
            free(pData->fieldList.varname[i]);
            if (pData->fieldList.path != NULL) free(pData->fieldList.path[i].buf);
        }
        free(pData->fieldList.name);
        free(pData->fieldList.varname);
        free(pData->fieldList.path);
    }
    free(pData->pszKey);
    msgPropDescrDestruct(pData->keyDescr);
    free(pData->keyDescr);
    free(pData->pszMmdbFile);
ENDfreeInstance


BEGINfreeWrkrInstance
    CODESTARTfreeWrkrInstance;
    if (pWrkrData->mmdb_is_open) close_mmdb(&pWrkrData->mmdb);
    pWrkrData->mmdb_is_open = 0;
    if (pWrkrData->mmdb_mutex_initialized) {
        pthread_mutex_destroy(&pWrkrData->mmdbMutex);
        pWrkrData->mmdb_mutex_initialized = 0;
    }
ENDfreeWrkrInstance


BEGINsetModCnf
    struct cnfparamvals *pvals = NULL;
    int i;
    CODESTARTsetModCnf;
    loadModConf->container = NULL;
    pvals = nvlstGetParams(lst, &modpblk, NULL);
    if (pvals == NULL) {
        LogError(0, RS_RET_MISSING_CNFPARAMS,
                 "mmdblookup: error processing module "
                 "config parameters missing [module(...)]");
        ABORT_FINALIZE(RS_RET_MISSING_CNFPARAMS);
    }

    if (Debug) {
        dbgprintf("module (global) param blk for mmdblookup:\n");
        cnfparamsPrint(&modpblk, pvals);
    }

    for (i = 0; i < modpblk.nParams; ++i) {
        if (!pvals[i].bUsed) continue;
        if (!strcmp(modpblk.descr[i].name, "container")) {
            CHKmalloc(loadModConf->container = es_str2cstr(pvals[i].val.d.estr, NULL));
        } else {
            dbgprintf(
                "mmdblookup: program error, non-handled "
                "param '%s' in setModCnf\n",
                modpblk.descr[i].name);
        }
    }

    if (loadModConf->container == NULL) {
        CHKmalloc(loadModConf->container = strdup(JSON_IPLOOKUP_NAME));
    }

finalize_it:
    if (pvals != NULL) cnfparamvalsDestruct(pvals, &modpblk);
ENDsetModCnf

static inline void setInstParamDefaults(instanceData *pData) {
    pData->pszKey = NULL;
    pData->keyDescr = NULL;
    pData->pszMmdbFile = NULL;
    pData->fieldList.nmemb = 0;
    pData->fieldList.path = NULL;
    pData->reloadOnHup = 1;
}

// Split "continent!code" into ["continent","code",NULL] once, at config load.
static rsRetVal splitFieldPath(const char *name, fieldPath_t *fp) {
    int c = 0;
    DEFiRet;
    CHKmalloc(fp->buf = strdup(name));
    fp->path[c++] = fp->buf;
    for (char *p = fp->buf; *p; p++) {
        if (*p == '!') {
            *p = '\0';
            if (c >= MAX_MMDB_FIELD_DEPTH) {
                parser_warnmsg("mmdblookup: field path '%s' exceeds %d components, ignored", name,
                               MAX_MMDB_FIELD_DEPTH);
                c = 0;
                break;
            }
            fp->path[c++] = p + 1;
        }
    }
    fp->path[c] = NULL;
finalize_it:
    RETiRet;
}

BEGINnewActInst
    struct cnfparamvals *pvals;
    int i;
    CODESTARTnewActInst;
    dbgprintf("newActInst (mmdblookup)\n");
    if ((pvals = nvlstGetParams(lst, &actpblk, NULL)) == NULL) {
        ABORT_FINALIZE(RS_RET_MISSING_CNFPARAMS);
    }

    CODE_STD_STRING_REQUESTnewActInst(1);
    CHKiRet(OMSRsetEntry(*ppOMSR, 0, NULL, OMSR_TPL_AS_MSG));
    CHKiRet(createInstance(&pData));
    setInstParamDefaults(pData);

    for (i = 0; i < actpblk.nParams; ++i) {
        if (!pvals[i].bUsed) continue;
        if (!strcmp(actpblk.descr[i].name, "key")) {
            CHKmalloc(pData->pszKey = es_str2cstr(pvals[i].val.d.estr, NULL));
            CHKmalloc(pData->keyDescr = calloc(1, sizeof(msgPropDescr_t)));
            CHKiRet(msgPropDescrFill(pData->keyDescr, (uchar *)pData->pszKey, strlen(pData->pszKey)));
        } else if (!strcmp(actpblk.descr[i].name, "mmdbfile")) {
            CHKmalloc(pData->pszMmdbFile = es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "fields")) {
            pData->fieldList.nmemb = pvals[i].val.d.ar->nmemb;
            CHKmalloc(pData->fieldList.name = calloc(pData->fieldList.nmemb, sizeof(char *)));
            CHKmalloc(pData->fieldList.varname = calloc(pData->fieldList.nmemb, sizeof(char *)));
            CHKmalloc(pData->fieldList.path = calloc(pData->fieldList.nmemb, sizeof(fieldPath_t)));
            for (int j = 0; j < pvals[i].val.d.ar->nmemb; ++j) {
                char *param;
                CHKmalloc(param = es_str2cstr(pvals[i].val.d.ar->arr[j], NULL));
                char *varname = NULL;
                char *name;
                if (*param == ':') {
                    char *b = strchr(param + 1, ':');
                    if (b == NULL) {
                        parser_errmsg("mmdblookup: missing closing colon: '%s'", param);
                        ABORT_FINALIZE(RS_RET_ERR);
                    }
                    *b = '\0'; /* split name & varname */
                    varname = param + 1;
                    name = b + 1;
                } else {
                    name = param;
                }
                if (*name == '!') ++name;
                CHKmalloc(pData->fieldList.name[j] = strdup(name));
                CHKiRet(splitFieldPath(name, &pData->fieldList.path[j]));
                char vnamebuf[1024];
                snprintf(vnamebuf, sizeof(vnamebuf), "%s!%s", loadModConf->container,
                         (varname == NULL) ? name : varname);
                CHKmalloc(pData->fieldList.varname[j] = strdup(vnamebuf));
                free(param);
            }
        } else if (!strcmp(actpblk.descr[i].name, "reloadonhup")) {
            pData->reloadOnHup = pvals[i].val.d.n;
        } else {
            dbgprintf(
                "mmdblookup: program error, non-handled"
                " param '%s'\n",
                actpblk.descr[i].name);
        }
    }

    CODE_STD_FINALIZERnewActInst;
    cnfparamvalsDestruct(pvals, &actpblk);
ENDnewActInst


BEGINdbgPrintInstInfo
    CODESTARTdbgPrintInstInfo;
ENDdbgPrintInstInfo


BEGINtryResume
    CODESTARTtryResume;
    iRet = wrkr_reopen_mmdb(pWrkrData);
ENDtryResume


// Convert a single MMDB leaf entry to a json_object.
static json_object *entry_data_to_json(const MMDB_entry_data_s *data) {
    switch (data->type) {
        case MMDB_DATA_TYPE_UTF8_STRING:
            return json_object_new_string_len(data->utf8_string, data->data_size);
        case MMDB_DATA_TYPE_DOUBLE:
            return json_object_new_double(data->double_value);
        case MMDB_DATA_TYPE_FLOAT:
            return json_object_new_double((double)data->float_value);
        case MMDB_DATA_TYPE_UINT16:
            return json_object_new_int(data->uint16);
        case MMDB_DATA_TYPE_UINT32:
            return json_object_new_int64((int64_t)data->uint32);
        case MMDB_DATA_TYPE_INT32:
            return json_object_new_int(data->int32);
        case MMDB_DATA_TYPE_UINT64:
#ifdef json_type_uint64
            return json_object_new_uint64(data->uint64);
#else
            if (data->uint64 <= (uint64_t)INT64_MAX) {
                return json_object_new_int64((int64_t)data->uint64);
            }

            char uint64Buf[sizeof("18446744073709551615")];
            if (snprintf(uint64Buf, sizeof(uint64Buf), "%" PRIu64, data->uint64) < 0) {
                return NULL;
            }
            uint64Buf[sizeof(uint64Buf) - 1] = '\0';
            return json_object_new_string(uint64Buf);
#endif
        case MMDB_DATA_TYPE_BOOLEAN:
            return json_object_new_boolean(data->boolean);
        default:
            dbgprintf("mmdblookup: unhandled MMDB data type %u\n", data->type);
            return NULL;
    }
}

// Walk MMDB_entry_data_list_s (depth-first) and build a json_object for Map/Array types.
// Returns the next unprocessed node.
static MMDB_entry_data_list_s *entry_data_list_to_json(MMDB_entry_data_list_s *node, json_object **result) {
    if (node == NULL) {
        *result = NULL;
        return NULL;
    }

    switch (node->entry_data.type) {
        case MMDB_DATA_TYPE_MAP: {
            json_object *map_obj = json_object_new_object();
            if (map_obj == NULL) {
                *result = NULL;
                return NULL;
            }

            uint32_t size = node->entry_data.data_size;
            node = node->next;
            for (uint32_t i = 0; i < size; i++) {
                if (node == NULL) {
                    dbgprintf("mmdblookup: malformed map data, not enough entries\n");
                    goto map_error;
                }
                if (node->entry_data.type != MMDB_DATA_TYPE_UTF8_STRING) {
                    dbgprintf("mmdblookup: unexpected map key type %u\n", node->entry_data.type);
                    goto map_error;
                }

                char *key = strndup(node->entry_data.utf8_string, node->entry_data.data_size);
                if (key == NULL) {
                    goto map_error;
                }

                node = node->next;

                json_object *value = NULL;
                node = entry_data_list_to_json(node, &value);
                if (value == NULL) {
                    free(key);
                    goto map_error;
                }
                json_object_object_add(map_obj, key, value);
                free(key);
            }

            *result = map_obj;
            return node;

        map_error:
            json_object_put(map_obj);
            *result = NULL;
            return NULL;
        }
        case MMDB_DATA_TYPE_ARRAY: {
            json_object *arr = json_object_new_array();
            if (arr == NULL) {
                *result = NULL;
                return NULL;
            }

            uint32_t size = node->entry_data.data_size;
            node = node->next;
            for (uint32_t i = 0; i < size; i++) {
                if (node == NULL) {
                    dbgprintf("mmdblookup: malformed array data, not enough entries\n");
                    goto array_error;
                }
                json_object *element = NULL;
                node = entry_data_list_to_json(node, &element);
                if (element == NULL) {
                    goto array_error;
                }
                json_object_array_add(arr, element);
            }

            *result = arr;
            return node;

        array_error:
            json_object_put(arr);
            *result = NULL;
            return NULL;
        }
        default:
            *result = entry_data_to_json(&node->entry_data);
            return node->next;
    }
}

// inet_pton() parses into the caller's buffer, where getaddrinfo(), used
// by MMDB_lookup_string(), allocates its result for every lookup.
static int parse_ip(const char *const ip, struct sockaddr_storage *const ss) {
    struct sockaddr_in *const sin = (struct sockaddr_in *)ss;
    struct sockaddr_in6 *const sin6 = (struct sockaddr_in6 *)ss;

    memset(ss, 0, sizeof(*ss));
    if (inet_pton(AF_INET, ip, &sin->sin_addr) == 1) {
        sin->sin_family = AF_INET;
        return 1;
    }
    if (inet_pton(AF_INET6, ip, &sin6->sin6_addr) == 1) {
        sin6->sin6_family = AF_INET6;
        return 1;
    }
    return 0;
}

BEGINdoAction_NoStrings
    smsg_t **ppMsg = (smsg_t **)pMsgData;
    smsg_t *pMsg = ppMsg[0];
    struct json_object *keyjson = NULL;
    const char *pszValue;
    instanceData *const pData = pWrkrData->pData;
    CODESTARTdoAction;
    /* key is given, so get the property json */
    rsRetVal localRet = msgGetJSONPropJSON(pMsg, pData->keyDescr, &keyjson);

    pthread_mutex_lock(&pWrkrData->mmdbMutex);
    /* a HUP that failed to reopen the file left it closed */
    if (!pWrkrData->mmdb_is_open) {
        CHKiRet(open_mmdb(pData->pszMmdbFile, &pWrkrData->mmdb));
        pWrkrData->mmdb_is_open = 1;
    }
    if (localRet != RS_RET_OK) {
        /* key not found in the message. nothing to do */
        ABORT_FINALIZE(RS_RET_OK);
    }
    /* key found, so get the value */
    pszValue = (char *)json_object_get_string(keyjson);
    if (pszValue == NULL) { /* json null object returns NULL! */
        pszValue = "";
    }

    struct sockaddr_storage ss;
    if (!parse_ip(pszValue, &ss)) {
        dbgprintf("'%s' is not an IPv4 or IPv6 address\n", pszValue);
        ABORT_FINALIZE(RS_RET_OK);
    }
    int mmdb_err;
    MMDB_lookup_result_s result = MMDB_lookup_sockaddr(&pWrkrData->mmdb, (struct sockaddr *)&ss, &mmdb_err);
    if (MMDB_IPV6_LOOKUP_IN_IPV4_DATABASE_ERROR == mmdb_err) {
        LogMsg(0, NO_ERRCODE, LOG_INFO,
               "mmdblookup: Tried to search for an IPv6 address in an IPv4-only DB"
               ", ignoring");
        ABORT_FINALIZE(RS_RET_OK);
    }
    if (MMDB_SUCCESS != mmdb_err) {
        dbgprintf("Got an error from the maxminddb library: %s\n", MMDB_strerror(mmdb_err));
        close_mmdb(&pWrkrData->mmdb);
        pWrkrData->mmdb_is_open = 0;
        ABORT_FINALIZE(RS_RET_IO_ERROR);
    }
    if (!result.found_entry) {
        dbgprintf("No entry found in database for '%s'\n", pszValue);
        ABORT_FINALIZE(RS_RET_OK);
    }

    // Look up each configured field directly by path.
    // Leaf values are converted without any intermediate data structures.
    // Map/Array fall back to walking the sub-entry list.
    for (int i = 0; i < pData->fieldList.nmemb; ++i) {
        const char *const *path = pData->fieldList.path[i].path;
        if (path[0] == NULL) {
            continue;
        }

        MMDB_entry_data_s entry_data;
        int status = MMDB_aget_value(&result.entry, &entry_data, path);
        if (status != MMDB_SUCCESS || !entry_data.has_data) {
            continue;
        }

        json_object *field_json = NULL;
        if (entry_data.type == MMDB_DATA_TYPE_MAP || entry_data.type == MMDB_DATA_TYPE_ARRAY) {
            // Map or Array: walk the sub-entry list.
            MMDB_entry_s sub_entry = {.mmdb = result.entry.mmdb, .offset = entry_data.offset};
            MMDB_entry_data_list_s *sub_list = NULL;

            status = MMDB_get_entry_data_list(&sub_entry, &sub_list);
            if (status == MMDB_SUCCESS && sub_list != NULL) {
                entry_data_list_to_json(sub_list, &field_json);
                MMDB_free_entry_data_list(sub_list);
            }
        } else {
            // Leaf: convert directly.
            field_json = entry_data_to_json(&entry_data);
        }

        if (field_json != NULL) {
            msgAddJSON(pMsg, (uchar *)pData->fieldList.varname[i], field_json, 0, 0);
        }
    }

finalize_it:
    pthread_mutex_unlock(&pWrkrData->mmdbMutex);
    json_object_put(keyjson);
ENDdoAction

// HUP handling for the worker...
BEGINdoHUPWrkr
    CODESTARTdoHUPWrkr;
    dbgprintf("mmdblookup: HUP received\n");
    if (pWrkrData->pData->reloadOnHup) {
        iRet = wrkr_reopen_mmdb(pWrkrData);
    }
ENDdoHUPWrkr


NO_LEGACY_CONF_parseSelectorAct


    BEGINmodExit CODESTARTmodExit;
ENDmodExit


BEGINqueryEtryPt
    CODESTARTqueryEtryPt;
    CODEqueryEtryPt_STD_OMOD_QUERIES;
    CODEqueryEtryPt_STD_OMOD8_QUERIES;
    CODEqueryEtryPt_STD_CONF2_setModCnf_QUERIES;
    CODEqueryEtryPt_STD_CONF2_OMOD_QUERIES;
    CODEqueryEtryPt_STD_CONF2_QUERIES;
    CODEqueryEtryPt_doHUPWrkr
ENDqueryEtryPt


BEGINmodInit()
    CODESTARTmodInit;
    /* we only support the current interface specification */
    *ipIFVersProvided = CURR_MOD_IF_VERSION;
    CODEmodInit_QueryRegCFSLineHdlr dbgprintf("mmdblookup: module compiled with rsyslog version %s.\n", VERSION);
ENDmodInit
