/* SPDX-License-Identifier: Apache-2.0 */
/* Redis output via the hiredis client library.
 * Copyright 2026 Rainer Gerhards and Adiscon GmbH.
 *
 * Concurrency & Locking
 * Action configuration is read-only after activation. Each worker owns
 * its connection and pipeline. The core serializes calls to the worker.
 *
 * See COPYING.ASL20 for the Apache License, Version 2.0.
 */

#include "config.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

#include <hiredis/hiredis.h>
#ifdef HIREDIS_SSL
    #include "hiredis_tls.h"
#endif

#include "rsyslog.h"
#include "action.h"
#include "conf.h"
#include "errmsg.h"
#include "module-template.h"
#include "parserif.h"

MODULE_TYPE_OUTPUT;
MODULE_TYPE_NOKEEP;
MODULE_CNFNAME("omhiredis")
DEF_OMOD_STATIC_DATA;

enum redis_mode { MODE_TEMPLATE, MODE_LIST, MODE_PUBLISH, MODE_SET, MODE_STREAM };

static const char *const mode_names[] = {"template", "queue", "publish", "set", "stream"};

/* Generate both the parser descriptors and the indices into the parsed
 * values from one list. String slots own their values after parsing. */
#define REDIS_STRINGS(X)            \
    X(SERVER, "server")             \
    X(SOCKET, "socketpath")         \
    X(PASSWORD, "serverpassword")   \
    X(TEMPLATE, "template")         \
    X(MODE, "mode")                 \
    X(KEY, "key")                   \
    X(FIELD, "stream.outField")     \
    X(ACK_KEY, "stream.keyAck")     \
    X(ACK_GROUP, "stream.groupAck") \
    X(ACK_ID, "stream.indexAck")    \
    REDIS_TLS_STRINGS(X)

#ifdef HIREDIS_SSL
    #define REDIS_TLS_STRINGS(X)     \
        X(CA_FILE, "ca_cert_bundle") \
        X(CA_DIR, "ca_cert_dir")     \
        X(CERT, "client_cert")       \
        X(CERT_KEY, "client_key")    \
        X(SERVER_NAME, "sni")
#else
    #define REDIS_TLS_STRINGS(X)
#endif

#define STRING_SLOT(slot, option) S_##slot,
enum redis_string { REDIS_STRINGS(STRING_SLOT) N_REDIS_STRINGS };
#undef STRING_SLOT

enum redis_setting {
    C_PORT = N_REDIS_STRINGS,
    C_TTL,
    C_LIMIT,
    C_RPUSH,
    C_DYNAKEY,
    C_ACK,
    C_DELETE,
    C_DYNA_ACK_KEY,
    C_DYNA_ACK_GROUP,
    C_DYNA_ACK_ID,
#ifdef HIREDIS_SSL
    C_TLS,
    C_TLS_VERIFY_NAME,
#endif
};

#define STRING_PARAM(slot, option) [S_##slot] = {option, eCmdHdlrGetWord, 0},
static struct cnfparamdescr redis_params[] = {
    REDIS_STRINGS(STRING_PARAM)[C_PORT] = {"serverport", eCmdHdlrInt, 0},
    [C_TTL] = {"expiration", eCmdHdlrInt, 0},
    [C_LIMIT] = {"stream.capacityLimit", eCmdHdlrNonNegInt, 0},
    [C_RPUSH] = {"userpush", eCmdHdlrBinary, 0},
    [C_DYNAKEY] = {"dynakey", eCmdHdlrBinary, 0},
    [C_ACK] = {"stream.ack", eCmdHdlrBinary, 0},
    [C_DELETE] = {"stream.del", eCmdHdlrBinary, 0},
    [C_DYNA_ACK_KEY] = {"stream.dynaKeyAck", eCmdHdlrBinary, 0},
    [C_DYNA_ACK_GROUP] = {"stream.dynaGroupAck", eCmdHdlrBinary, 0},
    [C_DYNA_ACK_ID] = {"stream.dynaIndexAck", eCmdHdlrBinary, 0},
#ifdef HIREDIS_SSL
    [C_TLS] = {"use_tls", eCmdHdlrBinary, 0},
    [C_TLS_VERIFY_NAME] = {"tls_verify_name", eCmdHdlrBinary, 0},
#endif
};
#undef STRING_PARAM

static struct cnfparamblk redis_config = {CNFPARAMBLK_VERSION, sizeof(redis_params) / sizeof(redis_params[0]),
                                          redis_params};

typedef struct {
    char *strings[N_REDIS_STRINGS];
    /* Negative slots refer to static strings. Slot zero is the payload. */
    int slots[N_REDIS_STRINGS];
    int port;
    int expiration;
    long long capacity;
    enum redis_mode mode;
    sbool right_push;
    sbool acknowledge;
    sbool delete_entry;
#ifdef HIREDIS_SSL
    sbool tls;
    sbool tls_verify_name;
#endif
    action_t *action;
} instanceData;

typedef struct {
    instanceData *pData;
    redisContext *client;
    size_t replies;
} wrkrInstanceData_t;

static void disconnect_redis(wrkrInstanceData_t *worker) {
    if (worker->client != NULL) redisFree(worker->client);
    worker->client = NULL;
    worker->replies = 0;
}

#ifdef HIREDIS_SSL
static int start_redis_tls(const instanceData *config, redisContext *client, const char **error) {
    const char *const *options = (const char *const *)config->strings;
    const char *const peer = options[S_SERVER_NAME] == NULL ? options[S_SERVER] : options[S_SERVER_NAME];
    SSL_CTX *tls = redis_tls_context(options[S_CA_FILE], options[S_CA_DIR], options[S_CERT], options[S_CERT_KEY]);
    if (tls == NULL) {
        *error = "check CA, client certificate and key";
        return REDIS_ERR;
    }
    const int result = redis_start_tls(client, tls, peer, config->tls_verify_name);
    SSL_CTX_free(tls);
    *error = client->errstr[0] ? client->errstr : "cannot configure Redis TLS peer";
    return result;
}
#endif

static rsRetVal open_redis(wrkrInstanceData_t *worker) {
    const instanceData *const config = worker->pData;
    const uchar *const name = actionGetName(config->action);
    const char *const path = config->strings[S_SOCKET];
    const char *const server = config->strings[S_SERVER] == NULL ? "127.0.0.1" : config->strings[S_SERVER];
    const struct timeval connect_timeout = {.tv_sec = 1, .tv_usec = 500000};

    if (config->strings[S_SERVER] == NULL && path != NULL) {
        LogMsg(0, RS_RET_OK, LOG_INFO, "omhiredis[%s]: trying connect to UDS socket '%s'", name, path);
        worker->client = redisConnectUnixWithTimeout(path, connect_timeout);
    } else {
        LogMsg(0, RS_RET_OK, LOG_INFO, "omhiredis[%s]: trying connect to '%s' at port %d", name, server, config->port);
        worker->client = redisConnectWithTimeout(server, config->port, connect_timeout);
    }
    redisContext *const client = worker->client;
    if (client == NULL || client->err) {
        LogError(0, RS_RET_REDIS_ERROR, "omhiredis[%s]: connection failed: %s", name,
                 client == NULL ? "could not allocate connection" : client->errstr);
        disconnect_redis(worker);
        return RS_RET_SUSPENDED;
    }
#ifdef HIREDIS_SSL
    const char *tls_error;
    if (config->tls && start_redis_tls(config, client, &tls_error) != REDIS_OK) {
        LogError(0, RS_RET_REDIS_ERROR, "omhiredis[%s]: Redis TLS handshake failed: %s", name, tls_error);
        disconnect_redis(worker);
        return RS_RET_SUSPENDED;
    }
#endif
    if (config->strings[S_PASSWORD] != NULL) {
        const char *auth[] = {"AUTH", config->strings[S_PASSWORD]};
        redisReply *const response = redisCommandArgv(client, 2, auth, NULL);
        if (response == NULL) {
            disconnect_redis(worker);
            return RS_RET_SUSPENDED;
        }
        const int rejected = response->type == REDIS_REPLY_ERROR;
        if (rejected) LogError(0, NO_ERRCODE, "omhiredis[%s]: error while authenticating: %s", name, response->str);
        freeReplyObject(response);
        if (rejected) {
            disconnect_redis(worker);
            return RS_RET_ERR;
        }
    }
    return RS_RET_OK;
}

static rsRetVal append_redis(wrkrInstanceData_t *worker, int argc, const char **argv, const size_t *lengths) {
    if (redisAppendCommandArgv(worker->client, argc, argv, lengths) != REDIS_OK) {
        LogError(0, RS_RET_REDIS_ERROR, "omhiredis[%s]: unable to queue Redis command: %s",
                 actionGetName(worker->pData->action), worker->client->errstr);
        disconnect_redis(worker);
        return RS_RET_SUSPENDED;
    }
    ++worker->replies;
    return RS_RET_OK;
}

/* Raw templates use hiredis's traditional ASCII space separation. Build
 * argv from spans so a literal percent cannot enter a format parser. */
static rsRetVal append_template(wrkrInstanceData_t *worker, const char *message) {
    size_t count = 0;
    for (const char *pos = message; *(pos += strspn(pos, " ")) != '\0'; pos += strcspn(pos, " ")) ++count;

    if (count == 0 || count > INT_MAX) {
        disconnect_redis(worker);
        return RS_RET_SUSPENDED;
    }
    const char **arguments = calloc(count, sizeof(*arguments));
    size_t *lengths = calloc(count, sizeof(*lengths));
    if (arguments == NULL || lengths == NULL) {
        free(arguments);
        free(lengths);
        disconnect_redis(worker);
        return RS_RET_OUT_OF_MEMORY;
    }

    const char *arg = message;
    for (size_t i = 0; i < count; ++i) {
        arg += strspn(arg, " ");
        arguments[i] = arg;
        lengths[i] = strcspn(arg, " ");
        arg += lengths[i];
    }
    const rsRetVal result = append_redis(worker, (int)count, arguments, lengths);
    free(lengths);
    free(arguments);
    return result;
}

static const char *resolve_argument(const instanceData *config, uchar **values, enum redis_string option) {
    const int slot = config->slots[option];
    return slot < 0 ? config->strings[option] : (const char *)values[slot];
}

static rsRetVal append_message(wrkrInstanceData_t *worker, uchar **values) {
    const instanceData *const config = worker->pData;
    const char *const payload = (const char *)values[0];
    const char *const key = resolve_argument(config, values, S_KEY);

    char number[32];
    const char *argv[8] = {NULL, key, payload};
    int argc = 3;
    switch (config->mode) {
        case MODE_TEMPLATE:
            return append_template(worker, payload);
        case MODE_LIST:
            argv[0] = config->right_push ? "RPUSH" : "LPUSH";
            break;
        case MODE_PUBLISH:
            argv[0] = "PUBLISH";
            break;
        case MODE_SET:
            argv[0] = "SET";
            if (config->expiration > 0) {
                snprintf(number, sizeof(number), "%d", config->expiration);
                argv[0] = "SETEX";
                argv[2] = number;
                argv[3] = payload;
                argc = 4;
            }
            break;
        case MODE_STREAM: {
            argv[0] = "XADD";
            argc = 2;
            if (config->capacity > 0) {
                snprintf(number, sizeof(number), "%lld", config->capacity);
                argv[argc++] = "MAXLEN";
                argv[argc++] = "~";
                argv[argc++] = number;
            }
            argv[argc++] = "*";
            argv[argc++] = config->strings[S_FIELD] == NULL ? "msg" : config->strings[S_FIELD];
            argv[argc++] = payload;
            break;
        }
        default:
            return RS_RET_ERR;
    }

    rsRetVal result = append_redis(worker, argc, argv, NULL);
    if (result != RS_RET_OK || (!config->acknowledge && !config->delete_entry)) return result;

    const char *const source = resolve_argument(config, values, S_ACK_KEY);
    const char *const index = resolve_argument(config, values, S_ACK_ID);
    if (config->acknowledge) {
        const char *ack[] = {"XACK", source, resolve_argument(config, values, S_ACK_GROUP), index};
        result = append_redis(worker, 4, ack, NULL);
    }
    if (result == RS_RET_OK && config->delete_entry) {
        const char *del[] = {"XDEL", source, index};
        result = append_redis(worker, 3, del, NULL);
    }
    return result;
}

BEGINcreateInstance
    CODESTARTcreateInstance;
ENDcreateInstance

BEGINfreeInstance
    CODESTARTfreeInstance;
    for (size_t i = 0; i < N_REDIS_STRINGS; ++i) free(pData->strings[i]);
ENDfreeInstance

BEGINcreateWrkrInstance
    CODESTARTcreateWrkrInstance;
ENDcreateWrkrInstance

BEGINfreeWrkrInstance
    CODESTARTfreeWrkrInstance;
    if (pWrkrData != NULL) disconnect_redis(pWrkrData);
ENDfreeWrkrInstance

BEGINdbgPrintInstInfo
    CODESTARTdbgPrintInstInfo;
    DBGPRINTF("omhiredis: mode=%s port=%d\n", mode_names[pData->mode], pData->port);
ENDdbgPrintInstInfo

BEGINisCompatibleWithFeature
    CODESTARTisCompatibleWithFeature;
    if (eFeat == sFEATURERepeatedMsgReduction) iRet = RS_RET_OK;
ENDisCompatibleWithFeature

BEGINsetActionInfo
    CODESTARTsetActionInfo;
    pData->action = pAction;
ENDsetActionInfo

BEGINtryResume
    CODESTARTtryResume;
    disconnect_redis(pWrkrData);
    CHKiRet(open_redis(pWrkrData));
    if (pWrkrData->pData->mode != MODE_PUBLISH) {
        redisReply *const role = redisCommand(pWrkrData->client, "ROLE");
        const int is_primary = role != NULL && role->type == REDIS_REPLY_ARRAY && role->elements > 0 &&
                               role->element[0]->type == REDIS_REPLY_STRING &&
                               strcmp(role->element[0]->str, "master") == 0;
        if (role != NULL) freeReplyObject(role);
        if (!is_primary) {
            LogError(0, RS_RET_REDIS_ERROR, "omhiredis[%s]: Redis ROLE did not identify a primary",
                     actionGetName(pWrkrData->pData->action));
            disconnect_redis(pWrkrData);
            ABORT_FINALIZE(RS_RET_SUSPENDED);
        }
    }
finalize_it:
ENDtryResume

BEGINbeginTransaction
    CODESTARTbeginTransaction;
    if (pWrkrData->replies != 0) disconnect_redis(pWrkrData);
ENDbeginTransaction

BEGINdoAction
    CODESTARTdoAction;
    if (pWrkrData->client == NULL) CHKiRet(open_redis(pWrkrData));
    CHKiRet(append_message(pWrkrData, ppString));
    iRet = RS_RET_DEFER_COMMIT;
finalize_it:
ENDdoAction

BEGINendTransaction
    CODESTARTendTransaction;
    while (pWrkrData->replies != 0) {
        void *reply = NULL;
        const int transport = redisGetReply(pWrkrData->client, &reply);
        redisReply *const response = reply;
        const int ok = transport == REDIS_OK && response != NULL && response->type != REDIS_REPLY_ERROR;
        if (!ok) {
            const char *const detail =
                response != NULL && response->type == REDIS_REPLY_ERROR ? response->str : pWrkrData->client->errstr;
            LogError(0, RS_RET_REDIS_ERROR, "omhiredis[%s]: Redis rejected or lost a queued command: %s",
                     actionGetName(pWrkrData->pData->action), detail);
        }
        if (response != NULL) freeReplyObject(response);
        if (!ok) {
            disconnect_redis(pWrkrData);
            ABORT_FINALIZE(RS_RET_SUSPENDED);
        }
        --pWrkrData->replies;
    }
finalize_it:
ENDendTransaction

static rsRetVal select_redis_mode(instanceData *config) {
    const char *const mode = config->strings[S_MODE];
    if (mode == NULL) {
        parser_warnmsg("omhiredis: no mode specified, setting it to 'template'");
    } else {
        size_t i = 0;
        while (i < sizeof(mode_names) / sizeof(mode_names[0]) && strcmp(mode_names[i], mode) != 0) ++i;
        if (i == sizeof(mode_names) / sizeof(mode_names[0])) {
            parser_errmsg("omhiredis: unsupported mode '%s'", mode);
            return RS_RET_MISSING_CNFPARAMS;
        }
        config->mode = (enum redis_mode)i;
    }
    if (config->mode != MODE_TEMPLATE && config->strings[S_KEY] == NULL) {
        parser_errmsg("omhiredis: mode %s requires a key", mode_names[config->mode]);
        return RS_RET_MISSING_CNFPARAMS;
    }
    if (config->strings[S_TEMPLATE] == NULL && config->mode == MODE_TEMPLATE) {
        parser_errmsg("omhiredis: selected mode requires a template");
        return RS_RET_MISSING_CNFPARAMS;
    }
    return RS_RET_OK;
}

BEGINnewActInst
    struct cnfparamvals *parsed = NULL;
    CODESTARTnewActInst;
    CHKiRet(createInstance(&pData));
    if ((parsed = nvlstGetParams(lst, &redis_config, NULL)) == NULL) ABORT_FINALIZE(RS_RET_MISSING_CNFPARAMS);

    for (size_t i = 0; i < N_REDIS_STRINGS; ++i) {
        pData->slots[i] = -1;
        if (parsed[i].bUsed) CHKmalloc(pData->strings[i] = es_str2cstr(parsed[i].val.d.estr, NULL));
    }
    CHKiRet(select_redis_mode(pData));

    if (pData->mode == MODE_STREAM && pData->strings[S_FIELD] == NULL)
        parser_warnmsg("omhiredis: no stream.outField set, using 'msg' as default");
    if (pData->strings[S_TEMPLATE] == NULL)
        parser_warnmsg("omhiredis: no template set, using RSYSLOG_ForwardFormat as default");

    pData->port = parsed[C_PORT].bUsed ? (int)parsed[C_PORT].val.d.n : 6379;
    pData->expiration = (int)parsed[C_TTL].val.d.n;
    pData->capacity = parsed[C_LIMIT].val.d.n;
    pData->right_push = parsed[C_RPUSH].val.d.n != 0;
    pData->acknowledge = pData->mode == MODE_STREAM && parsed[C_ACK].val.d.n != 0;
    pData->delete_entry = pData->mode == MODE_STREAM && parsed[C_DELETE].val.d.n != 0;

    if ((pData->acknowledge || pData->delete_entry) &&
        (pData->strings[S_ACK_KEY] == NULL || pData->strings[S_ACK_ID] == NULL ||
         (pData->acknowledge && pData->strings[S_ACK_GROUP] == NULL))) {
        parser_errmsg("omhiredis: stream acknowledgement and deletion need a key and index; XACK also needs a group");
        ABORT_FINALIZE(RS_RET_MISSING_CNFPARAMS);
    }
    if (pData->strings[S_SERVER] != NULL && pData->strings[S_SOCKET] != NULL)
        parser_warnmsg("omhiredis: both 'server' and 'socketpath' are set; 'socketpath' will be ignored");
#ifdef HIREDIS_SSL
    pData->tls = parsed[C_TLS].val.d.n != 0;
    pData->tls_verify_name = !parsed[C_TLS_VERIFY_NAME].bUsed || parsed[C_TLS_VERIFY_NAME].val.d.n != 0;
    if ((pData->strings[S_CERT] == NULL) != (pData->strings[S_CERT_KEY] == NULL)) {
        parser_errmsg("omhiredis: client_cert and client_key must be specified together");
        ABORT_FINALIZE(RS_RET_PARAM_ERROR);
    }
    if (pData->tls && pData->strings[S_SERVER_NAME] == NULL && pData->strings[S_SERVER] == NULL) {
        parser_errmsg("omhiredis: TLS requires either server or sni");
        ABORT_FINALIZE(RS_RET_PARAM_ERROR);
    }
    if (pData->tls && !pData->tls_verify_name)
        parser_warnmsg(
            "omhiredis: tls_verify_name=\"off\": the name in the Redis server certificate is not checked, any "
            "holder of a certificate from a trusted CA can impersonate the server");
#endif

    static const struct {
        enum redis_setting dynamic;
        enum redis_string value;
    } bindings[] = {
        {C_DYNAKEY, S_KEY},
        {C_DYNA_ACK_KEY, S_ACK_KEY},
        {C_DYNA_ACK_GROUP, S_ACK_GROUP},
        {C_DYNA_ACK_ID, S_ACK_ID},
    };
    int template_count = 1;
    for (size_t i = 0; i < sizeof(bindings) / sizeof(bindings[0]); ++i) {
        if (parsed[bindings[i].dynamic].val.d.n == 0) continue;
        if (pData->strings[bindings[i].value] == NULL) {
            parser_warnmsg("omhiredis: %s requires %s; ignoring %s", redis_params[bindings[i].dynamic].name,
                           redis_params[bindings[i].value].name, redis_params[bindings[i].dynamic].name);
            continue;
        }
        pData->slots[bindings[i].value] = template_count++;
    }

    CODE_STD_STRING_REQUESTnewActInst(template_count);
    const char *const template =
        pData->strings[S_TEMPLATE] == NULL ? "RSYSLOG_ForwardFormat" : pData->strings[S_TEMPLATE];
    uchar *template_copy = NULL;
    CHKmalloc(template_copy = (uchar *)strdup(template));
    CHKiRet(OMSRsetEntry(*ppOMSR, 0, template_copy, OMSR_NO_RQD_TPL_OPTS));
    for (size_t i = 0; i < sizeof(bindings) / sizeof(bindings[0]); ++i) {
        const enum redis_string value = bindings[i].value;
        if (pData->slots[value] > 0) {
            CHKmalloc(template_copy = (uchar *)strdup(pData->strings[value]));
            CHKiRet(OMSRsetEntry(*ppOMSR, pData->slots[value], template_copy, OMSR_NO_RQD_TPL_OPTS));
        }
    }
    CODE_STD_FINALIZERnewActInst;
    if (parsed != NULL) cnfparamvalsDestruct(parsed, &redis_config);
ENDnewActInst

NO_LEGACY_CONF_parseSelectorAct

    BEGINmodExit CODESTARTmodExit;
ENDmodExit

BEGINqueryEtryPt
    CODESTARTqueryEtryPt;
    CODEqueryEtryPt_SetActionInfo_IF_OMOD_QUERIES;
    CODEqueryEtryPt_STD_OMOD_QUERIES;
    CODEqueryEtryPt_STD_OMOD8_QUERIES;
    CODEqueryEtryPt_STD_CONF2_OMOD_QUERIES;
    CODEqueryEtryPt_TXIF_OMOD_QUERIES;
ENDqueryEtryPt

BEGINmodInit()
    CODESTARTmodInit;
    *ipIFVersProvided = CURR_MOD_IF_VERSION;
    CODEmodInit_QueryRegCFSLineHdlr
#ifdef HIREDIS_SSL
        if (redisInitOpenSSL() != REDIS_OK) ABORT_FINALIZE(RS_RET_ERR);
#endif
ENDmodInit
