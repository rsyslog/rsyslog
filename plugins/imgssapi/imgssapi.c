/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Rainer Gerhards and Adiscon GmbH.
 *
 * Compatibility input for the legacy imgssapi directives. The directive
 * references, the legacy reference at 44dc38da8, and the fixtures in
 * tests/testsuites/gssapi-legacy provide the compatibility contract. Listener and session lifecycle follow the rsyslog
 * tcpsrv and netstream interfaces. The credential probe uses the GSS-API C bindings (RFC 2744) and the Kerberos
 * mechanism OID (RFC 4121).
 */
#include "config.h"

#include <gssapi/gssapi.h>
#include <stdlib.h>
#include <string.h>

#include "rsyslog.h"
#include "dirty.h"
#include "cfsysline.h"
#include "module-template.h"
#include "errmsg.h"
#include "net.h"
#include "netstrm.h"
#include "prop.h"
#include "tcpsrv.h"
#include "unicode-helper.h"

MODULE_TYPE_INPUT;
MODULE_TYPE_NOKEEP;
MODULE_CNFNAME("imgssapi")
DEF_IMOD_STATIC_DATA;
DEFobjCurrIf(net) DEFobjCurrIf(netstrm) DEFobjCurrIf(prop) DEFobjCurrIf(tcps_sess) DEFobjCurrIf(tcpsrv)

    typedef struct {
    uchar *port;
    uchar *portFile;
    uchar *service;
    int maxSessions;
    int timeoutSeconds;
    int permitPlain;
    int keepAlive;
} listenerOptions;

struct modConfData_s {
    listenerOptions options;
    tcpsrv_t *server;
    int haveCredentials;
};

/* The legacy parser registers addresses once. At the end of each parse the
 * completed settings, including their strings, move to that configuration. */
static listenerOptions parsing;
static modConfData_t *running;

static rsRetVal resetOptions(uchar *unused ATTR_UNUSED, void *arg ATTR_UNUSED) {
    free(parsing.service);
    free(parsing.portFile);
    /* Reset affects the options of the single listener, even after ServerRun.
     * The selected listen port survives ResetConfigVariables. */
    parsing = (listenerOptions){.port = parsing.port, .maxSessions = 200, .timeoutSeconds = 10};
    return RS_RET_OK;
}

static rsRetVal selectPort(void *arg ATTR_UNUSED, uchar *port) {
    /* Dynamic allocation needs a port file at the point ServerRun is parsed. */
    const int dynamic = strcmp((const char *)port, "0") == 0;
    if (*port < '0' || (dynamic && parsing.portFile == NULL)) {
        free(port);
        port = ustrdup(UCHAR_CONSTANT("514"));
        if (port == NULL) return RS_RET_OUT_OF_MEMORY;
    }
    free(parsing.port);
    parsing.port = port;
    return RS_RET_OK;
}

static rsRetVal setTimeout(void *arg ATTR_UNUSED, int seconds) {
    if (seconds < 0) {
        LogError(0, RS_RET_PARAM_ERROR, "imgssapi: negative token I/O timeout (%d seconds)", seconds);
        return RS_RET_PARAM_ERROR;
    }
    parsing.timeoutSeconds = seconds;
    return RS_RET_OK;
}

/* Probe before opening the listener. Without acceptor credentials a strict
 * listener must stay closed; an explicitly permitted TCP listener may run. */
static int canAcceptGSS(const uchar *service) {
    const char *name = service == NULL ? "host" : (const char *)service;
    gss_buffer_desc text = {strlen(name), (void *)name};
    gss_name_t imported = GSS_C_NO_NAME;
    gss_cred_id_t credentials = GSS_C_NO_CREDENTIAL;
    gss_OID_desc oid = {9, (void *)"\x2a\x86\x48\x86\xf7\x12\x01\x02\x02"};
    gss_OID_set_desc kerberos = {1, &oid};
    OM_uint32 minor, ignored;
    OM_uint32 major = gss_import_name(&minor, &text, GSS_C_NT_HOSTBASED_SERVICE, &imported);
    if (major == GSS_S_COMPLETE) {
        major = gss_acquire_cred(&minor, imported, GSS_C_INDEFINITE, &kerberos, GSS_C_ACCEPT, &credentials, NULL, NULL);
    }
    if (credentials != GSS_C_NO_CREDENTIAL) gss_release_cred(&ignored, &credentials);
    if (imported != GSS_C_NO_NAME) gss_release_name(&ignored, &imported);
    if (major != GSS_S_COMPLETE) {
        LogError(0, RS_RET_GSS_ERR,
                 "imgssapi: unable to acquire Kerberos acceptor credentials for %s "
                 "(GSS major %lu, minor %lu)",
                 name, (unsigned long)major, (unsigned long)minor);
    }
    return major == GSS_S_COMPLETE;
}

struct peer_permissions {
    int kerberos;
    int plain;
};

static struct peer_permissions peerPermissions(const modConfData_t *conf, struct sockaddr *addr, const char *host) {
    return (struct peer_permissions){
        .kerberos = conf->haveCredentials && net.isAllowedSender2(UCHAR_CONSTANT("GSS"), addr, host, 1),
        .plain = conf->options.permitPlain && net.isAllowedSender2(UCHAR_CONSTANT("TCP"), addr, host, 1),
    };
}

static int admitHost(struct sockaddr *addr, char *host, void *serverData, void *sessionData ATTR_UNUSED) {
    const struct peer_permissions perm = peerPermissions(serverData, addr, host);
    return perm.kerberos || perm.plain;
}

static rsRetVal configurePeer(tcpsrv_t *server, tcps_sess_t *session, char *info ATTR_UNUSED) {
    const modConfData_t *conf = server->pUsr;
    netstrm_t *stream = session->pStrm;
    struct sockaddr_storage *addr;
    rsRetVal rc = netstrm.GetRemAddr(stream, &addr);
    if (rc != RS_RET_OK) return rc;

    /* The admission callback runs before tcpsrv finalizes this session.
     * Resolve its protocol permissions here, against its own peer identity. */
    const struct peer_permissions perm =
        peerPermissions(conf, (struct sockaddr *)addr, (const char *)propGetSzStr(session->fromHost));
    if (!perm.kerberos && !perm.plain) return RS_RET_HOST_NOT_PERMITTED;
    if (stream->Drvr.SetGSSParameters == NULL) return RS_RET_INTERFACE_NOT_SUPPORTED;
    return stream->Drvr.SetGSSParameters(stream->pDrvrData, (const char *)conf->options.service,
                                         conf->options.timeoutSeconds, perm.kerberos, perm.plain);
}

static rsRetVal readSession(
    tcps_sess_t *session, char *buffer, size_t capacity, ssize_t *length, int *oserr, unsigned *direction) {
    *length = (ssize_t)capacity;
    return netstrm.Rcv(session->pStrm, (uchar *)buffer, length, oserr, direction);
}

static rsRetVal closeSession(tcps_sess_t *session) {
    netstrm_t *stream = session->pStrm;
    /* Plain TCP flushes a final unterminated line. A GSS peer must finish
     * the application frame before the protected stream ends. */
    rsRetVal frameStatus = RS_RET_OK;
    if (stream->Drvr.IsGSSPlain != NULL && stream->Drvr.IsGSSPlain(stream->pDrvrData)) {
        frameStatus = tcps_sess.PrepareClose(session);
    }
    rsRetVal closeStatus = tcps_sess.Close(session);
    return frameStatus == RS_RET_OK ? closeStatus : frameStatus;
}

static rsRetVal configurePort(tcpsrv_t *server, const listenerOptions *options) {
    DEFiRet;
    tcpLstnParams_t *params = calloc(1, sizeof(*params));
    CHKmalloc(params);
    CHKmalloc(params->pszPort = ustrdup(options->port));
    if (options->portFile != NULL) CHKmalloc(params->pszLstnPortFileName = ustrdup(options->portFile));
    params->bSuppOctetFram = 1;
    CHKiRet(tcpsrv.SetInputName(server, params, UCHAR_CONSTANT("imgssapi")));
    /* configureTCPListen takes ownership on every return path. */
    return tcpsrv.configureTCPListen(server, params);

finalize_it:
    if (params != NULL) {
        if (params->pInputName != NULL) prop.Destruct(&params->pInputName);
        free((void *)params->pszInputName);
        free((void *)params->pszPort);
        free((void *)params->pszLstnPortFileName);
        free(params);
    }
    RETiRet;
}

static rsRetVal startListener(modConfData_t *conf) {
    DEFiRet;
    tcpsrv_t *server = NULL;
    conf->haveCredentials = canAcceptGSS(conf->options.service);
    if (!conf->haveCredentials && !conf->options.permitPlain) return RS_RET_GSS_ERR;
    CHKiRet(tcpsrv.Construct(&server));
    CHKiRet(tcpsrv.SetUsrP(server, conf));
    CHKiRet(tcpsrv.SetDrvrName(server, UCHAR_CONSTANT("gssapi")));
    CHKiRet(tcpsrv.SetDrvrMode(server, 1));
    /* Legacy receivers accept both integrity-only and confidential records. */
    CHKiRet(tcpsrv.SetDrvrAuthMode(server, UCHAR_CONSTANT("integrity")));
    CHKiRet(tcpsrv.SetOrigin(server, UCHAR_CONSTANT("imgssapi")));
    CHKiRet(tcpsrv.SetNumWrkr(server, 1));
    CHKiRet(tcpsrv.SetSessMax(server, conf->options.maxSessions));
    CHKiRet(tcpsrv.SetKeepAlive(server, conf->options.keepAlive));
    CHKiRet(tcpsrv.SetCBOpenLstnSocks(server, tcpsrv.create_tcp_socket));
    CHKiRet(tcpsrv.SetCBIsPermittedHost(server, admitHost));
    CHKiRet(tcpsrv.SetCBOnSessAccept(server, configurePeer));
    CHKiRet(tcpsrv.SetCBRcvData(server, readSession));
    CHKiRet(tcpsrv.SetCBOnRegularClose(server, closeSession));
    CHKiRet(tcpsrv.SetCBOnErrClose(server, tcps_sess.Close));
    CHKiRet(configurePort(server, &conf->options));
    CHKiRet(tcpsrv.ConstructFinalize(server));
    conf->server = server;
    return RS_RET_OK;
finalize_it:
    if (server != NULL) tcpsrv.Destruct(&server);
    RETiRet;
}

BEGINbeginCnfLoad
    CODESTARTbeginCnfLoad;
    free(parsing.port);
    parsing.port = NULL;
    resetOptions(NULL, NULL);
ENDbeginCnfLoad

BEGINendCnfLoad
    CODESTARTendCnfLoad;
    pModConf->options = parsing;
    parsing = (listenerOptions){0};
ENDendCnfLoad

BEGINcheckCnf
    CODESTARTcheckCnf;
ENDcheckCnf

BEGINactivateCnf
    CODESTARTactivateCnf;
    running = pModConf;
ENDactivateCnf

BEGINwillRun
    CODESTARTwillRun;
    if (running == NULL || running->options.port == NULL) {
        iRet = RS_RET_NO_RUN;
    } else {
        net.PrintAllowedSenders(2); /* TCP */
        net.PrintAllowedSenders(3); /* GSS */
    }
ENDwillRun

BEGINrunInput
    CODESTARTrunInput;
    CHKiRet(startListener(running));
    iRet = tcpsrv.Run(running->server);
finalize_it:
ENDrunInput

BEGINafterRun
    CODESTARTafterRun;
    if (running != NULL && running->server != NULL) tcpsrv.Destruct(&running->server);
ENDafterRun

BEGINfreeCnf
    CODESTARTfreeCnf;
    if (pModConf != NULL) {
        if (pModConf == running) {
            /* The input thread is joined by now. Other listeners also use the
             * legacy TCP ACL while their workers are being shut down. */
            net.clearAllowedSenders(UCHAR_CONSTANT("GSS"));
            net.clearAllowedSenders(UCHAR_CONSTANT("TCP"));
            running = NULL;
        }
        if (pModConf->server != NULL) tcpsrv.Destruct(&pModConf->server);
        free(pModConf->options.port);
        free(pModConf->options.portFile);
        free(pModConf->options.service);
    }
ENDfreeCnf

BEGINisCompatibleWithFeature
    CODESTARTisCompatibleWithFeature;
    if (eFeat == sFEATURENonCancelInputTermination) iRet = RS_RET_OK;
ENDisCompatibleWithFeature

BEGINmodExit
    CODESTARTmodExit;
    free(parsing.port);
    parsing.port = NULL;
    resetOptions(NULL, NULL);
    objRelease(prop, CORE_COMPONENT);
    objRelease(netstrm, LM_NETSTRMS_FILENAME);
    objRelease(tcps_sess, LM_TCPSRV_FILENAME);
    objRelease(tcpsrv, LM_TCPSRV_FILENAME);
    objRelease(net, LM_NET_FILENAME);
ENDmodExit

BEGINqueryEtryPt
    CODESTARTqueryEtryPt;
    CODEqueryEtryPt_STD_IMOD_QUERIES;
    CODEqueryEtryPt_STD_CONF2_QUERIES;
    CODEqueryEtryPt_IsCompatibleWithFeature_IF_OMOD_QUERIES;
ENDqueryEtryPt

BEGINmodInit()
    CODESTARTmodInit;
    *ipIFVersProvided = CURR_MOD_IF_VERSION;
    CODEmodInit_QueryRegCFSLineHdlr CHKiRet(objUse(net, LM_NET_FILENAME));
    CHKiRet(objUse(netstrm, LM_NETSTRMS_FILENAME));
    CHKiRet(objUse(prop, CORE_COMPONENT));
    CHKiRet(objUse(tcps_sess, LM_TCPSRV_FILENAME));
    CHKiRet(objUse(tcpsrv, LM_TCPSRV_FILENAME));
    CHKiRet(omsdRegCFSLineHdlr(UCHAR_CONSTANT("inputgssserverrun"), 0, eCmdHdlrGetWord, selectPort, NULL,
                               STD_LOADABLE_MODULE_ID));
    CHKiRet(omsdRegCFSLineHdlr(UCHAR_CONSTANT("inputgssserverservicename"), 0, eCmdHdlrGetWord, NULL, &parsing.service,
                               STD_LOADABLE_MODULE_ID));
    CHKiRet(omsdRegCFSLineHdlr(UCHAR_CONSTANT("inputgsslistenportfilename"), 0, eCmdHdlrGetWord, NULL,
                               &parsing.portFile, STD_LOADABLE_MODULE_ID));
    CHKiRet(omsdRegCFSLineHdlr(UCHAR_CONSTANT("inputgssservermaxsessions"), 0, eCmdHdlrInt, NULL, &parsing.maxSessions,
                               STD_LOADABLE_MODULE_ID));
    CHKiRet(omsdRegCFSLineHdlr(UCHAR_CONSTANT("inputgssservertokeniotimeout"), 0, eCmdHdlrInt, setTimeout, NULL,
                               STD_LOADABLE_MODULE_ID));
    CHKiRet(omsdRegCFSLineHdlr(UCHAR_CONSTANT("inputgssserverpermitplaintcp"), 0, eCmdHdlrBinary, NULL,
                               &parsing.permitPlain, STD_LOADABLE_MODULE_ID));
    CHKiRet(omsdRegCFSLineHdlr(UCHAR_CONSTANT("inputgssserverkeepalive"), 0, eCmdHdlrBinary, NULL, &parsing.keepAlive,
                               STD_LOADABLE_MODULE_ID));
    CHKiRet(omsdRegCFSLineHdlr(UCHAR_CONSTANT("resetconfigvariables"), 1, eCmdHdlrCustomHandler, resetOptions, NULL,
                               STD_LOADABLE_MODULE_ID));
ENDmodInit
