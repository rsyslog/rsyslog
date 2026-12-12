/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Rainer Gerhards and Adiscon GmbH.
 *
 * Compatibility adapter for the documented omgssapi selector and directives.
 * This implementation uses the Apache-2.0 module-template and tcpclt interfaces.
 * It calls the netstream API for transport and the GSS driver owns Kerberos I/O.
 * The legacy configuration fixtures specify the wire and configuration behavior.
 * The Apache-2.0 compression reference is tools/omfwd.c at a5f540344, lines
 * 2061-2098 (the single-message compression path).
 *
 * Concurrency & Locking: the configuration loader owns mutable defaults.
 * Actions reference their own configuration generation. Every action worker
 * owns its framed TCP client and connection; workers share no mutable I/O state.
 */

#include "config.h"
#include <ctype.h>
#include <limits.h>
#include <netdb.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "rsyslog.h"
#include "syslogd-types.h"
#include "conf.h"
#include "cfsysline.h"
#include "module-template.h"
#include "errmsg.h"
#include "glbl.h"
#include "net.h"
#include "netstrms.h"
#include "netstrm.h"
#include "tcpclt.h"

MODULE_TYPE_OUTPUT
MODULE_TYPE_NOKEEP
MODULE_CNFNAME("omgssapi")
DEF_OMOD_STATIC_DATA
DEFobjCurrIf(glbl);
DEFobjCurrIf(netstrms);
DEFobjCurrIf(netstrm);
DEFobjCurrIf(tcpclt);

struct modConfData_s {
    rsconf_t *conf;
    uchar *service;
    uchar *defaultTemplate;
    unsigned timeoutSeconds;
    int integrityOnly;
};

static modConfData_t *loading;
enum { defaultTimeoutSeconds = 10 };

typedef struct {
    modConfData_t *settings;
    uchar *host;
    uchar *port;
    TCPFRAMINGMODE framing;
    int compression;
} instanceData;

typedef struct {
    instanceData *pData;
    tcpclt_t *client;
    netstrms_t *transport;
    netstrm_t *connection;
} wrkrInstanceData_t;

static void clearDefaults(modConfData_t *settings) {
    free(settings->service);
    free(settings->defaultTemplate);
    settings->service = NULL;
    settings->defaultTemplate = NULL;
    settings->timeoutSeconds = defaultTimeoutSeconds;
    settings->integrityOnly = 0;
}

BEGINbeginCnfLoad
    CODESTARTbeginCnfLoad;
    pModConf->conf = pConf;
    pModConf->timeoutSeconds = defaultTimeoutSeconds;
    loading = pModConf;
ENDbeginCnfLoad

BEGINendCnfLoad
    CODESTARTendCnfLoad;
    loading = NULL;
ENDendCnfLoad

BEGINcheckCnf
    CODESTARTcheckCnf;
ENDcheckCnf

BEGINactivateCnf
    CODESTARTactivateCnf;
    (void)pModConf;
ENDactivateCnf

BEGINfreeCnf
    CODESTARTfreeCnf;
    if (loading == pModConf) loading = NULL;
    clearDefaults(pModConf);
ENDfreeCnf

static rsRetVal resetDefaults(uchar **cursor ATTR_UNUSED, void *unused ATTR_UNUSED) {
    if (loading != NULL) clearDefaults(loading);
    return RS_RET_OK;
}

static rsRetVal setService(void *unused ATTR_UNUSED, uchar *value) {
    free(loading->service);
    loading->service = value;
    return RS_RET_OK;
}

static rsRetVal setTemplate(void *unused ATTR_UNUSED, uchar *value) {
    free(loading->defaultTemplate);
    loading->defaultTemplate = value;
    return RS_RET_OK;
}

static rsRetVal setProtection(void *unused ATTR_UNUSED, uchar *value) {
    rsRetVal result = RS_RET_OK;
    if (!strcmp((char *)value, "encryption"))
        loading->integrityOnly = 0;
    else if (!strcmp((char *)value, "integrity"))
        loading->integrityOnly = 1;
    else {
        LogError(0, RS_RET_INVALID_PARAMS, "omgssapi: unknown GSSMode '%s'", value);
        result = RS_RET_INVALID_PARAMS;
    }
    free(value);
    return result;
}

static rsRetVal setTimeout(void *unused ATTR_UNUSED, int seconds) {
    if (seconds < 0) {
        LogError(0, RS_RET_PARAM_ERROR, "omgssapi: GSSTokenIOTimeout must be zero or positive");
        return RS_RET_PARAM_ERROR;
    }
    loading->timeoutSeconds = (unsigned)seconds;
    return RS_RET_OK;
}

BEGINcreateInstance
    CODESTARTcreateInstance;
    pData->framing = TCP_FRAMING_OCTET_STUFFING;
    pData->settings = loading;
ENDcreateInstance

BEGINfreeInstance
    CODESTARTfreeInstance;
    free(pData->host);
    free(pData->port);
ENDfreeInstance

BEGINdbgPrintInstInfo
    CODESTARTdbgPrintInstInfo;
    DBGPRINTF("omgssapi target %s:%s\n", pData->host, pData->port);
ENDdbgPrintInstInfo

BEGINisCompatibleWithFeature
    CODESTARTisCompatibleWithFeature;
    if (eFeat == sFEATURERepeatedMsgReduction) iRet = RS_RET_OK;
ENDisCompatibleWithFeature

static rsRetVal disconnectWorker(void *context) {
    wrkrInstanceData_t *worker = context;
    if (worker->connection != NULL) netstrm.Destruct(&worker->connection);
    return RS_RET_OK;
}

static rsRetVal connectWorker(void *context) {
    wrkrInstanceData_t *worker = context;
    instanceData *action = worker->pData;
    const modConfData_t *settings = action->settings;
    DEFiRet;
    if (worker->connection != NULL) {
        if (netstrm.CheckConnection(worker->connection) == RS_RET_OK) return RS_RET_OK;
        disconnectWorker(worker);
    }
    CHKiRet(netstrms.CreateStrm(worker->transport, &worker->connection));
    CHKiRet(netstrm.ConstructFinalize(worker->connection));
    CHKiRet(netstrm.SetDrvrMode(worker->connection, 1));
    CHKiRet(
        netstrm.SetDrvrAuthMode(worker->connection, (uchar *)(settings->integrityOnly ? "integrity" : "encryption")));
    CHKiRet(netstrm.SetGSSOptions(worker->connection, settings->service, settings->timeoutSeconds));
    CHKiRet(netstrm.Connect(worker->connection, glbl.GetDefPFFamily(settings->conf), action->port, action->host, NULL));
finalize_it:
    if (iRet != RS_RET_OK) {
        disconnectWorker(worker);
        iRet = RS_RET_SUSPENDED;
    }
    RETiRet;
}

static rsRetVal sendFrame(void *context, char *bytes, size_t remaining) {
    wrkrInstanceData_t *worker = context;
    while (remaining > 0) {
        ssize_t sent = remaining > SSIZE_MAX ? SSIZE_MAX : (ssize_t)remaining;
        rsRetVal result = netstrm.Send(worker->connection, (uchar *)bytes, &sent);
        if (result != RS_RET_OK || sent <= 0) return RS_RET_SUSPENDED;
        bytes += sent;
        remaining -= (size_t)sent;
    }
    return RS_RET_OK;
}

static void freeWorkerResources(wrkrInstanceData_t *worker) {
    disconnectWorker(worker);
    if (worker->transport != NULL) netstrms.Destruct(&worker->transport);
    if (worker->client != NULL) tcpclt.Destruct(&worker->client);
}

BEGINcreateWrkrInstance
    CODESTARTcreateWrkrInstance;
    CHKiRet(netstrms.Construct(&pWrkrData->transport));
    CHKiRet(netstrms.SetDrvrName(pWrkrData->transport, (uchar *)"gssapi"));
    CHKiRet(netstrms.ConstructFinalize(pWrkrData->transport));
    CHKiRet(tcpclt.Construct(&pWrkrData->client));
    CHKiRet(tcpclt.SetFraming(pWrkrData->client, pData->framing));
    CHKiRet(tcpclt.SetSendInit(pWrkrData->client, connectWorker));
    CHKiRet(tcpclt.SetSendFrame(pWrkrData->client, sendFrame));
    CHKiRet(tcpclt.SetSendPrepRetry(pWrkrData->client, disconnectWorker));
finalize_it:
    if (iRet != RS_RET_OK) {
        freeWorkerResources(pWrkrData);
        free(pWrkrData);
        pWrkrData = NULL;
    }
ENDcreateWrkrInstance

BEGINfreeWrkrInstance
    CODESTARTfreeWrkrInstance;
    freeWorkerResources(pWrkrData);
ENDfreeWrkrInstance

BEGINtryResume
    CODESTARTtryResume;
    iRet = connectWorker(pWrkrData);
ENDtryResume

BEGINdoAction
    CODESTARTdoAction;
    instanceData *action = pWrkrData->pData;
    char *message = (char *)ppString[0];
    size_t size = strnlen(message, (size_t)glbl.GetMaxLine(action->settings->conf));
    Bytef *compressed = NULL;
    /* An empty expansion emits no record. tcpclt requires a nonempty payload. */
    if (size == 0) return RS_RET_OK;
    if (action->compression != 0 && size > CONF_MIN_SIZE_FOR_COMPRESS) {
        uLongf capacity = compressBound(size);
        CHKmalloc(compressed = malloc(1 + capacity));
        compressed[0] = 'z';
        if (compress2(compressed + 1, &capacity, (Bytef *)message, size, action->compression) == Z_OK &&
            capacity + 1 < size) {
            message = (char *)compressed;
            size = capacity + 1;
        }
    }
    if (tcpclt.Send(pWrkrData->client, pWrkrData, message, size) != RS_RET_OK) {
        disconnectWorker(pWrkrData);
        iRet = RS_RET_SUSPENDED;
    }
finalize_it:
    free(compressed);
ENDdoAction

/* The selector options are single-letter flags separated by commas. Legacy
 * readers warn and skip an unrecognized entry, retaining other valid flags. */
static uchar *parseOptions(uchar *text, instanceData *action) {
    if (*text != '(') return text;
    ++text;
    for (;;) {
        uchar *end = text + strcspn((char *)text, ",)");
        if (text[0] == 'o')
            action->framing = TCP_FRAMING_OCTET_COUNTING;
        else if (text[0] == 'z' && isdigit(text[1]))
            action->compression = text[1] - '0';
        else
            LogError(0, NO_ERRCODE, "omgssapi: ignoring invalid forwarding option");
        if (*end == ')') return end + 1;
        if (*end == '\0') {
            LogError(0, NO_ERRCODE, "omgssapi: unterminated forwarding options");
            return end;
        }
        text = end + 1;
    }
}

static rsRetVal parseTarget(uchar **cursor, instanceData *action) {
    uchar *host = *cursor;
    uchar *end;
    const int bracketed = *host == '[';
    if (bracketed) {
        ++host;
        end = (uchar *)strchr((char *)host, ']');
        if (end == NULL) goto invalid;
    } else {
        end = host + strcspn((char *)host, ":;# \t\r\n");
    }
    if (end == host) goto invalid;
    action->host = (uchar *)strndup((char *)host, end - host);
    if (action->host == NULL) return RS_RET_OUT_OF_MEMORY;
    if (bracketed) ++end;
    if (*end == ':') {
        uchar *port = ++end;
        end += strspn((char *)port, "0123456789");
        if (end == port) goto invalid;
        action->port = (uchar *)strndup((char *)port, end - port);
    } else {
        action->port = (uchar *)strdup("514");
    }
    if (action->port == NULL) return RS_RET_OUT_OF_MEMORY;
    if (*end && *end != ';' && *end != '#' && !isspace(*end)) goto invalid;
    *cursor = end;
    return RS_RET_OK;
invalid:
    LogError(0, RS_RET_CONFIG_ERROR, "omgssapi: invalid forwarding destination '%s'", *cursor);
    return RS_RET_CONFIG_ERROR;
}

BEGINparseSelectorAct
    static const char prefix[] = ":omgssapi:";
    CODESTARTparseSelectorAct;
    if (strncmp((char *)p, prefix, sizeof(prefix) - 1) != 0) return RS_RET_CONFLINE_UNPROCESSED;
    CODE_STD_STRING_REQUESTparseSelectorAct(1) CHKiRet(createInstance(&pData));
    p = parseOptions(p + sizeof(prefix) - 1, pData);
    CHKiRet(parseTarget(&p, pData));
    uchar *format = loading->defaultTemplate;
    if (format == NULL) format = (uchar *)"RSYSLOG_TraditionalForwardFormat";
    CHKiRet(cflineParseTemplateName(&p, *ppOMSR, 0, OMSR_NO_RQD_TPL_OPTS, format));
    CODE_STD_FINALIZERparseSelectorAct
ENDparseSelectorAct

BEGINmodExit
    CODESTARTmodExit;
    objRelease(tcpclt, LM_TCPCLT_FILENAME);
    objRelease(netstrm, LM_NETSTRM_FILENAME);
    objRelease(netstrms, LM_NETSTRMS_FILENAME);
    objRelease(glbl, CORE_COMPONENT);
ENDmodExit

BEGINqueryEtryPt
    CODESTARTqueryEtryPt;
    CODEqueryEtryPt_STD_OMOD_QUERIES;
    CODEqueryEtryPt_STD_OMOD8_QUERIES;
    CODEqueryEtryPt_STD_CONF2_QUERIES;
    CODEqueryEtryPt_STD_CONF2_CNFNAME_QUERIES;
ENDqueryEtryPt

BEGINmodInit()
    CODESTARTmodInit;
    *ipIFVersProvided = CURR_MOD_IF_VERSION;
    CODEmodInit_QueryRegCFSLineHdlr CHKiRet(objUse(glbl, CORE_COMPONENT));
    CHKiRet(objUse(netstrms, LM_NETSTRMS_FILENAME));
    CHKiRet(objUse(netstrm, LM_NETSTRM_FILENAME));
    CHKiRet(objUse(tcpclt, LM_TCPCLT_FILENAME));
    CHKiRet(omsdRegCFSLineHdlr((uchar *)"actiongssforwarddefaulttemplate", 0, eCmdHdlrGetWord, setTemplate, NULL,
                               STD_LOADABLE_MODULE_ID));
    CHKiRet(omsdRegCFSLineHdlr((uchar *)"gssforwardservicename", 0, eCmdHdlrGetWord, setService, NULL,
                               STD_LOADABLE_MODULE_ID));
    CHKiRet(omsdRegCFSLineHdlr((uchar *)"gssmode", 0, eCmdHdlrGetWord, setProtection, NULL, STD_LOADABLE_MODULE_ID));
    CHKiRet(omsdRegCFSLineHdlr((uchar *)"gsstokeniotimeout", 0, eCmdHdlrInt, setTimeout, NULL, STD_LOADABLE_MODULE_ID));
    CHKiRet(omsdRegCFSLineHdlr((uchar *)"resetconfigvariables", 1, eCmdHdlrCustomHandler, resetDefaults, NULL,
                               STD_LOADABLE_MODULE_ID));
ENDmodInit
