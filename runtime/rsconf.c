/* SPDX-License-Identifier: Apache-2.0 */

/* rsconf.c - the rsyslog configuration system.
 *
 * Module begun 2011-04-19 by Rainer Gerhards
 *
 * Copyright 2011-2023 Adiscon GmbH.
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
#include "config.h"
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include <assert.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <pwd.h>
#include <grp.h>
#include <stdarg.h>
#include <pthread.h>
#include <time.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/socket.h>

#include "rsyslog.h"
#include "obj.h"
#include "srUtils.h"
#include "ruleset.h"
#include "modules.h"
#include "conf.h"
#include "queue.h"
#include "rsconf.h"
#include "cfsysline.h"
#include "errmsg.h"
#include "action.h"
#include "glbl.h"
#include "unicode-helper.h"
#include "omshell.h"
#include "omusrmsg.h"
#include "omfwd.h"
#include "omfile.h"
#include "ompipe.h"
#include "omdiscard.h"
#include "pmrfc5424.h"
#include "pmrfc3164.h"
#include "smfile.h"
#include "smtradfile.h"
#include "smfwd.h"
#include "smtradfwd.h"
#include "parser.h"
#include "outchannel.h"
#include "threads.h"
#include "datetime.h"
#include "parserif.h"
#include "modules.h"
#include "dirty.h"
#include "template.h"
#include "timezones.h"
#include "ratelimit.h"
#include "atomic.h"
#include "translate.h"
#include "reload-describe.h"
#ifdef HAVE_LIBYAML
    #include "yamlconf.h"
#endif

extern char *yytext;
extern int yylineno;
extern int yyparse(void);
/* static data */
DEFobjStaticHelpers;
DEFobjCurrIf(ruleset) DEFobjCurrIf(module) DEFobjCurrIf(conf) DEFobjCurrIf(glbl) DEFobjCurrIf(parser)
    DEFobjCurrIf(datetime)

    /* exported static data */
    rsconf_t *runConf = NULL; /* the currently running config */
rsconf_t *loadConf = NULL; /* the config currently being loaded (no concurrent config load supported!) */
static const char cfgModRefSrc[] = "cfgmodules";

#ifdef HAVE_LIBSYSTEMD
/* module readiness barrier: modules that need startup time call rsconfRegisterReadiness(),
 * then rsconfSignalReady() once initialised. When global(systemd.notifyReadyDelay="on")
 * is configured, rsconfWaitForModulesReady() blocks until all registered modules have
 * signalled, then sd_notify(READY=1) can fire safely. The whole barrier is compiled only
 * when systemd support is present; on non-systemd builds, rsconf.h provides inline no-ops
 * for Register/Signal so opt-in modules need no #ifdef guards of their own. */
static pthread_mutex_t mutModulesReady = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t condModulesReady;
static pthread_once_t onceModulesReadyCond = PTHREAD_ONCE_INIT;
static clockid_t clockModulesReady = CLOCK_REALTIME;
static int nModulesPendingReady = 0;
static int bModulesReadyWaitStarted = 0;
static int bModulesReadyWaitActive = 0;
static int bModulesReadyNotifySent = 0;

static void initModulesReadyCond(void) {
    pthread_condattr_t attr;

    if (pthread_condattr_init(&attr) != 0) {
        pthread_cond_init(&condModulesReady, NULL);
        return;
    }
    if (pthread_condattr_setclock(&attr, CLOCK_MONOTONIC) == 0) {
        clockModulesReady = CLOCK_MONOTONIC;
    }
    if (pthread_cond_init(&condModulesReady, &attr) != 0) {
        pthread_cond_init(&condModulesReady, NULL);
        clockModulesReady = CLOCK_REALTIME;
    }
    pthread_condattr_destroy(&attr);
}

int rsconfShouldDelayReadyNotify(rsconf_t *cnf) {
    return cnf != NULL && cnf->globals.systemdNotifyReadyDelay;
}

void rsconfRegisterReadiness(void) {
    pthread_once(&onceModulesReadyCond, initModulesReadyCond);
    if (!rsconfShouldDelayReadyNotify(runConf)) return;

    pthread_mutex_lock(&mutModulesReady);
    if (bModulesReadyNotifySent) {
        /* Reload-time module setup happens after the one-shot systemd READY=1. */
    } else if (bModulesReadyWaitActive) {
        LogError(0, RS_RET_SYS_ERR,
                 "rsyslogd: module registered readiness after systemd READY wait "
                 "started - ignoring late registration");
    } else if (bModulesReadyWaitStarted) {
        /* The initial barrier already closed; do not corrupt the pending count. */
    } else {
        ++nModulesPendingReady;
    }
    pthread_mutex_unlock(&mutModulesReady);
}

void rsconfSignalReady(void) {
    pthread_once(&onceModulesReadyCond, initModulesReadyCond);
    if (!rsconfShouldDelayReadyNotify(runConf)) return;

    pthread_mutex_lock(&mutModulesReady);
    if (nModulesPendingReady > 0 && --nModulesPendingReady == 0) pthread_cond_broadcast(&condModulesReady);
    pthread_mutex_unlock(&mutModulesReady);
}

/* Wait up to 60 s for all registered modules to signal readiness. */
void rsconfWaitForModulesReady(void) {
    struct timespec ts;
    pthread_once(&onceModulesReadyCond, initModulesReadyCond);
    pthread_mutex_lock(&mutModulesReady);
    bModulesReadyWaitStarted = 1;
    bModulesReadyWaitActive = 1;
    pthread_mutex_unlock(&mutModulesReady);

    if (clock_gettime(clockModulesReady, &ts) != 0) {
        LogError(errno, RS_RET_SYS_ERR, "rsyslogd: cannot compute module readiness timeout - sending READY=1 anyway");
        pthread_mutex_lock(&mutModulesReady);
        bModulesReadyWaitActive = 0;
        pthread_mutex_unlock(&mutModulesReady);
        return;
    }
    ts.tv_sec += 60;
    pthread_mutex_lock(&mutModulesReady);
    while (nModulesPendingReady > 0) {
        const int rc = pthread_cond_timedwait(&condModulesReady, &mutModulesReady, &ts);
        if (rc == ETIMEDOUT) {
            LogError(0, RS_RET_TIMED_OUT,
                     "rsyslogd: timed out waiting for input modules to signal readiness "
                     "(%d module(s) outstanding) - sending READY=1 anyway",
                     nModulesPendingReady);
            break;
        } else if (rc != 0) {
            LogError(0, RS_RET_SYS_ERR,
                     "rsyslogd: pthread_cond_timedwait error %d waiting for module "
                     "readiness - sending READY=1 anyway",
                     rc);
            break;
        }
    }
    bModulesReadyWaitActive = 0;
    pthread_mutex_unlock(&mutModulesReady);
}

void rsconfReadyNotifySent(void) {
    pthread_once(&onceModulesReadyCond, initModulesReadyCond);
    pthread_mutex_lock(&mutModulesReady);
    bModulesReadyNotifySent = 1;
    pthread_mutex_unlock(&mutModulesReady);
}
#endif /* HAVE_LIBSYSTEMD */

/* hardcoded standard templates (used for defaults) */
static uchar template_DebugFormat[] =
    "\"Debug line with all properties:\nFROMHOST: '%FROMHOST%', fromhost-ip: "
    "'%fromhost-ip%', HOSTNAME: '%HOSTNAME%', PRI: %PRI%,\nsyslogtag '%syslogtag%', programname: '%programname%', "
    "APP-NAME: '%APP-NAME%', PROCID: '%PROCID%', MSGID: '%MSGID%',\nTIMESTAMP: '%TIMESTAMP%', "
    "STRUCTURED-DATA: '%STRUCTURED-DATA%',\nmsg: '%msg%'\nescaped msg: '%msg:::drop-cc%'\ninputname: %inputname% "
    "rawmsg: '%rawmsg%'\n$!:%$!%\n$.:%$.%\n$/:%$/%\n\n\"";
static uchar template_SyslogProtocol23Format[] =
    "\"<%PRI%>1 %TIMESTAMP:::date-rfc3339% %HOSTNAME% %APP-NAME% "
    "%PROCID% %MSGID% %STRUCTURED-DATA% %msg%\n\"";
static uchar template_SyslogRFC5424Format[] =
    "\"<%PRI%>1 %TIMESTAMP:::date-rfc3339% %HOSTNAME% %APP-NAME% "
    "%PROCID% %MSGID% %STRUCTURED-DATA% %msg%\"";
static uchar template_TraditionalFileFormat[] = "=RSYSLOG_TraditionalFileFormat";
static uchar template_FileFormat[] = "=RSYSLOG_FileFormat";
static uchar template_ForwardFormat[] = "=RSYSLOG_ForwardFormat";
static uchar template_TraditionalForwardFormat[] = "=RSYSLOG_TraditionalForwardFormat";
static uchar template_WallFmt[] =
    "\"\r\n\7Message from syslogd@%HOSTNAME% at %timegenerated% ...\r\n "
    "%syslogtag%%msg%\n\r\"";
static uchar template_StdUsrMsgFmt[] = "\" %syslogtag%%msg%\n\r\"";
static uchar template_StdDBFmt[] =
    "\"insert into SystemEvents (Message, Facility, FromHost, Priority, "
    "DeviceReportedTime, ReceivedAt, InfoUnitID, SysLogTag) values ('%msg%', %syslogfacility%, "
    "'%HOSTNAME%', %syslogpriority%, '%timereported:::date-mysql%', '%timegenerated:::date-mysql%', %iut%, "
    "'%syslogtag%')\",SQL";
static uchar template_StdPgSQLFmt[] =
    "\"insert into SystemEvents (Message, Facility, FromHost, Priority, "
    "DeviceReportedTime, ReceivedAt, InfoUnitID, SysLogTag) values ('%msg%', %syslogfacility%, "
    "'%HOSTNAME%', %syslogpriority%, '%timereported:::date-pgsql%', '%timegenerated:::date-pgsql%', %iut%, "
    "'%syslogtag%')\",STDSQL";
static uchar template_spoofadr[] = "\"%fromhost-ip%\"";
static uchar template_SysklogdFileFormat[] = "\"%TIMESTAMP% %HOSTNAME% %syslogtag%%msg:::sp-if-no-1st-sp%%msg%\n\"";
static uchar template_StdJSONFmt[] =
    "\"{\\\"message\\\":\\\"%msg:::json%\\\",\\\"fromhost\\\":\\\""
    "%HOSTNAME:::json%\\\",\\\"facility\\\":\\\"%syslogfacility-text%\\\",\\\"priority\\\":\\\""
    "%syslogpriority-text%\\\",\\\"timereported\\\":\\\"%timereported:::date-rfc3339%\\\",\\\"timegenerated\\\":\\\""
    "%timegenerated:::date-rfc3339%\\\"}\"";
static uchar template_FullJSONFmt[] =
    "\"{\\\"message\\\":\\\"%msg:::json%\\\","
    "\\\"fromhost\\\":\\\"%HOSTNAME:::json%\\\","
    "\\\"programname\\\":\\\"%programname%\\\","
    "\\\"procid\\\":\\\"%PROCID%\\\","
    "\\\"msgid\\\":\\\"%MSGID%\\\","
    "\\\"facility\\\":\\\"%syslogfacility-text%\\\","
    "\\\"priority\\\":\\\"%syslogpriority-text%\\\","
    "\\\"timereported\\\":\\\"%timereported:::date-rfc3339%\\\","
    "\\\"timegenerated\\\":\\\"%timegenerated:::date-rfc3339%\\\"}\"";
static uchar template_StdClickHouseFmt[] =
    "\"INSERT INTO rsyslog.SystemEvents (severity, facility, "
    "timestamp, hostname, tag, message) VALUES (%syslogseverity%, %syslogfacility%, "
    "'%timereported:::date-unixtimestamp%', '%hostname%', '%syslogtag%', '%msg%')\",SQL";
static uchar template_StdOmSenderTrack_senderid[] =
    "\"%fromhost-ip%\""; /* default template for omsendertrack "senderid" parameter*/
static uchar template_PerSourceKey[] = "\"%hostname%\""; /* default template for per-source ratelimiting */
/* end templates */

/* tables for interfacing with the v6 config system (as far as we need to) */
static struct cnfparamdescr inppdescr[] = {{"type", eCmdHdlrString, CNFPARAM_REQUIRED}};
static struct cnfparamblk inppblk = {CNFPARAMBLK_VERSION, sizeof(inppdescr) / sizeof(struct cnfparamdescr), inppdescr};

static struct cnfparamdescr parserpdescr[] = {{"type", eCmdHdlrString, CNFPARAM_REQUIRED},
                                              {"name", eCmdHdlrString, CNFPARAM_REQUIRED}};
static struct cnfparamblk parserpblk = {CNFPARAMBLK_VERSION, sizeof(parserpdescr) / sizeof(struct cnfparamdescr),
                                        parserpdescr};

/* ratelimit() */
static struct cnfparamdescr ratelimitpdescr[] = {{"name", eCmdHdlrString, CNFPARAM_REQUIRED},
                                                 {"interval", eCmdHdlrInt, 0},
                                                 {"burst", eCmdHdlrInt, 0},
                                                 {"severity", eCmdHdlrSeverity, 0},
                                                 {"policy", eCmdHdlrString, 0},
                                                 {"policyWatch", eCmdHdlrBinary, 0},
                                                 {"policyWatchDebounce", eCmdHdlrString, 0},
                                                 {"perSource", eCmdHdlrBinary, 0},
                                                 {"perSourcePolicy", eCmdHdlrString, 0},
                                                 {"perSourceKeyTpl", eCmdHdlrString, 0},
                                                 {"perSourceMaxStates", eCmdHdlrInt, 0},
                                                 {"perSourceTopN", eCmdHdlrInt, 0}};
static struct cnfparamblk ratelimitpblk = {CNFPARAMBLK_VERSION, sizeof(ratelimitpdescr) / sizeof(struct cnfparamdescr),
                                           ratelimitpdescr};

int rsconfNeedDropPriv(rsconf_t *const cnf) {
    return ((cnf->globals.gidDropPriv != 0) || (cnf->globals.uidDropPriv != 0));
}

static void cnfSetDefaults(rsconf_t *pThis) {
#ifdef ENABLE_LIBCAPNG
    pThis->globals.bAbortOnFailedLibcapngSetup = 1;
    pThis->globals.bCapabilityDropEnabled = 1;
#endif
    pThis->globals.bAbortOnUncleanConfig = 0;
    pThis->globals.bAbortOnFailedQueueStartup = 0;
    pThis->globals.compatConfigFormatLegacy = COMPAT_CONFIGFORMAT_ENABLE;
    pThis->globals.compatConfigFormatSyslogd = COMPAT_CONFIGFORMAT_ENABLE;
    pThis->globals.compatConfigFormatProperty = COMPAT_CONFIGFORMAT_ENABLE;
    pThis->globals.compatDefaultsSecure = COMPAT_DEFAULTS_SECURE_WARN;
    pThis->globals.bStrictWouldReject = 0;
    pThis->globals.bReduceRepeatMsgs = 0;
    pThis->globals.bDebugPrintTemplateList = 1;
    pThis->globals.bDebugPrintModuleList = 0;
    pThis->globals.bDebugPrintCfSysLineHandlerList = 0;
    pThis->globals.bLogStatusMsgs = DFLT_bLogStatusMsgs;
    pThis->globals.bAllMsgToStderr = 0;
    pThis->globals.bErrMsgToStderr = 1;
    pThis->globals.maxErrMsgToStderr = -1;
    pThis->globals.umask = -1;
    pThis->globals.gidDropPrivKeepSupplemental = 0;
    pThis->globals.abortOnIDResolutionFail = 1;
    pThis->templates.root = NULL;
    pThis->templates.last = NULL;
    pThis->templates.lastStatic = NULL;
    pThis->actions.nbrActions = 0;
    pThis->actions.iActionNbr = 0;
    pThis->actions.action_names = NULL;
    pThis->actions.n_action_names = 0;
    pThis->actions.n_action_names_alloc = 0;
    pThis->globals.pszWorkDir = NULL;
    pThis->globals.bDropMalPTRMsgs = 0;
    pThis->globals.operatingStateFile = NULL;
    pThis->globals.iGnuTLSLoglevel = 0;
    pThis->globals.debugOnShutdown = 0;
    pThis->globals.pszDfltNetstrmDrvrCAF = NULL;
    pThis->globals.pszDfltNetstrmDrvrCRLF = NULL;
    pThis->globals.pszDfltNetstrmDrvrCertFile = NULL;
    pThis->globals.pszDfltNetstrmDrvrKeyFile = NULL;
    pThis->globals.pszDfltNetstrmDrvr = NULL;
    pThis->globals.oversizeMsgErrorFile = NULL;
    pThis->globals.oversizeMsgErrorFileSizeLimit = 0;
    pThis->globals.reportOversizeMsg = 1;
    pThis->globals.oversizeMsgInputMode = 0;
    pThis->globals.reportChildProcessExits = REPORT_CHILD_PROCESS_EXITS_ERRORS;
    pThis->globals.bActionReportSuspension = 1;
    pThis->globals.bActionReportSuspensionCont = 0;
    pThis->globals.janitorInterval = 10;
    pThis->globals.reloadOnHUP = 0;
    pThis->globals.reportNewSenders = 0;
    pThis->globals.reportGoneAwaySenders = 0;
    pThis->globals.senderStatsTimeout = 12 * 60 * 60; /* 12 hr timeout for senders */
    pThis->globals.senderKeepTrack = 0;
    pThis->globals.inputTimeoutShutdown = 1000;
    pThis->globals.iDefPFFamily = PF_UNSPEC;
    pThis->globals.ACLAddHostnameOnFail = 0;
    pThis->globals.ACLDontResolve = 0;
    pThis->globals.bDisableDNS = 0;
    pThis->globals.bProcessInternalMessages = 0;
    const char *const log_dflt = getenv("RSYSLOG_DFLT_LOG_INTERNAL");
    if (log_dflt != NULL && !strcmp(log_dflt, "1")) pThis->globals.bProcessInternalMessages = 1;
    pThis->globals.iMaxOpenFiles = 0;
    pThis->globals.glblDevOptions = 0;
    pThis->globals.intMsgRateLimitItv = 60;
    pThis->globals.intMsgRateLimitBurst = 100;
    pThis->globals.intMsgsSeverityFilter = DFLT_INT_MSGS_SEV_FILTER;
    pThis->globals.permitCtlC = glblPermitCtlC;

    pThis->globals.actq_dflt_toQShutdown = 10;
    pThis->globals.actq_dflt_toActShutdown = 1000;
    pThis->globals.actq_dflt_toEnq = 2000;
    pThis->globals.actq_dflt_toWrkShutdown = 60000;

    pThis->globals.ruleset_dflt_toQShutdown = 1500;
    pThis->globals.ruleset_dflt_toActShutdown = 1000;
    pThis->globals.ruleset_dflt_toEnq = 2000;
    pThis->globals.ruleset_dflt_toWrkShutdown = 60000;

    pThis->globals.dnscacheDefaultTTL = 24 * 60 * 60;
    pThis->globals.dnscacheEnableTTL = 0;
    pThis->globals.netSendTimeout = 0;
    pThis->globals.shutdownQueueDoubleSize = 0;
    pThis->globals.optionDisallowWarning = 1;
    pThis->globals.bSupportCompressionExtension = 1;
#ifdef ENABLE_LIBLOGGING_STDLOG
    pThis->globals.stdlog_hdl = stdlog_open("rsyslogd", 0, STDLOG_SYSLOG, NULL);
    pThis->globals.stdlog_chanspec = NULL;
#endif
    pThis->globals.iMaxLine = 8096;
    pThis->globals.prometheusMaxNameLength = 1024;
    pThis->globals.prometheusMaxResponseSize = 16U * 1024U * 1024U;

    /* timezone specific*/
    pThis->timezones.tzinfos = NULL;
    pThis->timezones.ntzinfos = 0;

    /* queue params */
    pThis->globals.mainQ.iMainMsgQueueSize = 100000;
    pThis->globals.mainQ.iMainMsgQHighWtrMark = 80000;
    pThis->globals.mainQ.iMainMsgQLowWtrMark = 20000;
    pThis->globals.mainQ.iMainMsgQDiscardMark = -1;
    pThis->globals.mainQ.iMainMsgQDiscardSeverity = 8;
    pThis->globals.mainQ.iMainMsgQueueNumWorkers = 2;
    pThis->globals.mainQ.MainMsgQueType = QUEUETYPE_FIXED_ARRAY;
    pThis->globals.mainQ.pszMainMsgQFName = NULL;
    pThis->globals.mainQ.iMainMsgQueMaxFileSize = 1024 * 1024;
    pThis->globals.mainQ.iMainMsgQPersistUpdCnt = 0;
    pThis->globals.mainQ.bMainMsgQSyncQeueFiles = 0;
    pThis->globals.mainQ.iMainMsgQtoQShutdown = 1500;
    pThis->globals.mainQ.iMainMsgQtoActShutdown = 1000;
    pThis->globals.mainQ.iMainMsgQtoEnq = 2000;
    pThis->globals.mainQ.iMainMsgQtoWrkShutdown = 60000;
    pThis->globals.mainQ.iMainMsgQWrkMinMsgs = 40000;
    pThis->globals.mainQ.iMainMsgQDeqSlowdown = 0;
    pThis->globals.mainQ.iMainMsgQueMaxDiskSpace = 0;
    pThis->globals.mainQ.iMainMsgQueDeqBatchSize = 256;
    pThis->globals.mainQ.bMainMsgQSaveOnShutdown = 1;
    pThis->globals.mainQ.iMainMsgQueueDeqtWinFromHr = 0;
    pThis->globals.mainQ.iMainMsgQueueDeqtWinToHr = 25;
    pThis->pMsgQueue = NULL;

    pThis->globals.parser.cCCEscapeChar = '#';
    pThis->globals.parser.bDropTrailingLF = 1;
    pThis->globals.parser.bDropTrailingCR = 0;
    pThis->globals.parser.bEscapeCCOnRcv = 1;
    pThis->globals.parser.bSpaceLFOnRcv = 0;
    pThis->globals.parser.bEscape8BitChars = 0;
    pThis->globals.parser.bEscapeTab = 1;
    pThis->globals.parser.bParserEscapeCCCStyle = 0;
    pThis->globals.parser.bPermitSlashInProgramname = 0;
    pThis->globals.parser.bParseHOSTNAMEandTAG = 1;

    pThis->parsers.pDfltParsLst = NULL;
    pThis->parsers.pParsLstRoot = NULL;
}


/* Standard-Constructor
 */
BEGINobjConstruct(rsconf) /* be sure to specify the object type also in END macro! */
    cnfSetDefaults(pThis);
    lookupInitCnf(&pThis->lu_tabs);
    CHKiRet(dynstats_initCnf(&pThis->dynstats_buckets));
    CHKiRet(perctile_initCnf(&pThis->perctile_buckets));
    CHKiRet(ratelimit_cfgsInit(&pThis->ratelimit_cfgs));
    CHKiRet(llInit(&pThis->rulesets.llRulesets, rulesetDestructForLinkedList, rulesetKeyDestruct,
                   (int (*)(void *, void *))strcasecmp));
finalize_it:
    if (iRet != RS_RET_OK) {
        /* The statistics objects are globally registered and refer to pThis,
         * so they must be gone before it is freed. The functions called here
         * ignore parts that were not initialized. */
        ratelimit_cfgsDestruct(&pThis->ratelimit_cfgs);
        perctileBucketsDestruct(pThis);
        dynstats_destroyAllBuckets(pThis);
    }
ENDobjConstruct(rsconf)


/* ConstructionFinalizer
 */
static rsRetVal rsconfConstructFinalize(rsconf_t __attribute__((unused)) * pThis) {
    DEFiRet;
    ISOBJ_TYPE_assert(pThis, rsconf);
    RETiRet;
}


/* call freeCnf() module entry points.
 * Module references are released later, after all other config-owned objects
 * that may still call back into those modules have been destroyed.
 */
static void freeCnf(rsconf_t *pThis) {
    cfgmodules_etry_t *etry;
    etry = pThis->modules.root;
    while (etry != NULL) {
        if (etry->pMod->beginCnfLoad != NULL) {
            dbgprintf("calling freeCnf(%p) for module '%s'\n", etry->modCnf, (char *)module.GetName(etry->pMod));
            etry->pMod->freeCnf(etry->modCnf);
        }
        etry = etry->next;
    }
}

static void releaseCnfModRefs(rsconf_t *pThis) {
    cfgmodules_etry_t *etry, *del;
    etry = pThis->modules.root;
    while (etry != NULL) {
        del = etry;
        etry = etry->next;
        module.Release(cfgModRefSrc, &del->pMod);
        free(del);
    }
    pThis->modules.root = NULL;
}


static void freeActionNames(rsconf_t *pThis) {
    size_t i;

    for (i = 0; i < pThis->actions.n_action_names; ++i) {
        free(pThis->actions.action_names[i]);
    }
    free(pThis->actions.action_names);
    pThis->actions.action_names = NULL;
    pThis->actions.n_action_names = 0;
    pThis->actions.n_action_names_alloc = 0;
}

/* destructor for the rsconf object */
BEGINobjDestruct(rsconf) /* be sure to specify the object type also in END and CODESTART macros! */
    CODESTARTobjDestruct(rsconf);
    const rsRetVal graph_ret = ruleset_shutdown_local_graph(pThis);
    if (graph_ret != RS_RET_OK) LogError(0, graph_ret, "local queue graph shutdown failed during config teardown");
    ruleset_free_local_graph(pThis);
    freeCnf(pThis);
    tplDeleteAll(pThis);
    dynstats_destroyAllBuckets(pThis);
    perctileBucketsDestruct(pThis);
    ochDeleteAll(pThis);
    freeTimezones(pThis);
    parser.DestructParserList(&pThis->parsers.pDfltParsLst);
    parser.destroyMasterParserList(pThis->parsers.pParsLstRoot);
    free(pThis->globals.mainQ.pszMainMsgQFName);
    free(pThis->globals.pszConfDAGFile);
    free(pThis->globals.pszWorkDir);
    free(pThis->globals.operatingStateFile);
    free(pThis->globals.pszDfltNetstrmDrvrCAF);
    free(pThis->globals.pszDfltNetstrmDrvrCRLF);
    free(pThis->globals.pszDfltNetstrmDrvrCertFile);
    free(pThis->globals.pszDfltNetstrmDrvrKeyFile);
    free(pThis->globals.pszDfltNetstrmDrvr);
    free(pThis->globals.oversizeMsgErrorFile);
#ifdef ENABLE_LIBLOGGING_STDLOG
    stdlog_close(pThis->globals.stdlog_hdl);
    free(pThis->globals.stdlog_chanspec);
#endif
    lookupDestroyCnf(pThis);
    freeActionNames(pThis);
    llDestroy(&(pThis->rulesets.llRulesets));
    ratelimit_cfgsDestruct(&pThis->ratelimit_cfgs);
    releaseCnfModRefs(pThis);
    for (int i = 0; i < pThis->nSkippedProcSettings; ++i) free(pThis->skippedProcSettings[i]);
    free(pThis->skippedProcSettings);
    for (int i = 0; i < pThis->nRefusedModules; ++i) free(pThis->refusedModules[i]);
    free(pThis->refusedModules);
    qqueueDoneLoadCnf(pThis);
    for (int i = 0; i < pThis->nMainQFileNames; ++i) free(pThis->mainQFileNames[i]);
    free(pThis->mainQFileNames);
    reloadDescDestruct(pThis);
ENDobjDestruct(rsconf)


/* DebugPrint support for the rsconf object */
PROTOTYPEObjDebugPrint(rsconf);
BEGINobjDebugPrint(rsconf) /* be sure to specify the object type also in END and CODESTART macros! */
    cfgmodules_etry_t *modNode;

    dbgprintf("configuration object %p\n", pThis);
    dbgprintf("Global Settings:\n");
    dbgprintf("  bDebugPrintTemplateList.............: %d\n", pThis->globals.bDebugPrintTemplateList);
    dbgprintf("  bDebugPrintModuleList               : %d\n", pThis->globals.bDebugPrintModuleList);
    dbgprintf("  bDebugPrintCfSysLineHandlerList.....: %d\n", pThis->globals.bDebugPrintCfSysLineHandlerList);
    dbgprintf("  bLogStatusMsgs                      : %d\n", pThis->globals.bLogStatusMsgs);
    dbgprintf("  bErrMsgToStderr.....................: %d\n", pThis->globals.bErrMsgToStderr);
    dbgprintf("  drop Msgs with malicious PTR Record : %d\n", glbl.GetDropMalPTRMsgs(pThis));
    ruleset.DebugPrintAll(pThis);
    dbgprintf("\n");
    if (pThis->globals.bDebugPrintTemplateList) tplPrintList(pThis);
    if (pThis->globals.bDebugPrintModuleList) module.PrintList();
    if (pThis->globals.bDebugPrintCfSysLineHandlerList) dbgPrintCfSysLineHandlers();
    /* we use the now traditional messages, albeit they originally were expected to become
     * "streamlined". Also we do not add any more, as the config system ouputs this data in
     * any case and we have seen no need for more info in the past 10+ years.
     */
    dbgprintf("Main queue size %d messages.\n", pThis->globals.mainQ.iMainMsgQueueSize);
    dbgprintf("Main queue worker threads: %d, wThread shutdown: %d, Perists every %d updates.\n",
              pThis->globals.mainQ.iMainMsgQueueNumWorkers, pThis->globals.mainQ.iMainMsgQtoWrkShutdown,
              pThis->globals.mainQ.iMainMsgQPersistUpdCnt);
    dbgprintf("Main queue timeouts: shutdown: %d, action completion shutdown: %d, enq: %d\n",
              pThis->globals.mainQ.iMainMsgQtoQShutdown, pThis->globals.mainQ.iMainMsgQtoActShutdown,
              pThis->globals.mainQ.iMainMsgQtoEnq);
    dbgprintf("Main queue watermarks: high: %d, low: %d, discard: %d, discard-severity: %d\n",
              pThis->globals.mainQ.iMainMsgQHighWtrMark, pThis->globals.mainQ.iMainMsgQLowWtrMark,
              pThis->globals.mainQ.iMainMsgQDiscardMark, pThis->globals.mainQ.iMainMsgQDiscardSeverity);
    dbgprintf("Main queue save on shutdown %d, max disk space allowed %lld\n",
              pThis->globals.mainQ.bMainMsgQSaveOnShutdown, pThis->globals.mainQ.iMainMsgQueMaxDiskSpace);
    dbgprintf("Work Directory: '%s'.\n", glbl.GetWorkDir(pThis));
    ochPrintList(pThis);
    dbgprintf("Modules used in this configuration:\n");
    for (modNode = pThis->modules.root; modNode != NULL; modNode = modNode->next) {
        dbgprintf("    %s\n", module.GetName(modNode->pMod));
    }
    CODESTARTobjDebugPrint(rsconf);
ENDobjDebugPrint(rsconf)


static rsRetVal parserProcessCnf(struct cnfobj *o) {
    struct cnfparamvals *pvals;
    modInfo_t *pMod;
    uchar *cnfModName = NULL;
    uchar *parserName = NULL;
    int paramIdx;
    void *parserInst;
    parser_t *myparser;
    DEFiRet;

    pvals = nvlstGetParams(o->nvlst, &parserpblk, NULL);
    if (pvals == NULL) {
        ABORT_FINALIZE(RS_RET_CONFIG_ERROR);
    }
    DBGPRINTF("input param blk after parserProcessCnf:\n");
    cnfparamsPrint(&parserpblk, pvals);
    paramIdx = cnfparamGetIdx(&parserpblk, "name");
    parserName = (uchar *)es_str2cstr(pvals[paramIdx].val.d.estr, NULL);
    if (parser.FindParser(loadConf->parsers.pParsLstRoot, &myparser, parserName) != RS_RET_PARSER_NOT_FOUND) {
        LogError(0, RS_RET_PARSER_NAME_EXISTS, "parser module name '%s' already exists", parserName);
        ABORT_FINALIZE(RS_RET_PARSER_NAME_EXISTS);
    }

    paramIdx = cnfparamGetIdx(&parserpblk, "type");
    cnfModName = (uchar *)es_str2cstr(pvals[paramIdx].val.d.estr, NULL);
    if ((pMod = module.FindWithCnfName(loadConf, cnfModName, eMOD_PARSER)) == NULL) {
        LogError(0, RS_RET_MOD_UNKNOWN, "parser module name '%s' is unknown", cnfModName);
        ABORT_FINALIZE(RS_RET_MOD_UNKNOWN);
    }
    if (pMod->mod.pm.newParserInst == NULL) {
        LogError(0, RS_RET_MOD_NO_PARSER_STMT, "parser module '%s' does not support parser() statement", cnfModName);
        ABORT_FINALIZE(RS_RET_MOD_NO_INPUT_STMT);
    }
    CHKiRet(pMod->mod.pm.newParserInst(o->nvlst, &parserInst));

    /* all well, so let's (try) to add parser to config */
    CHKiRet(parserConstructViaModAndName(pMod, parserName, parserInst));
finalize_it:
    free(cnfModName);
    free(parserName);
    cnfparamvalsDestruct(pvals, &parserpblk);
    RETiRet;
}


/* Process input() objects */
static rsRetVal inputProcessCnf(struct cnfobj *o) {
    struct cnfparamvals *pvals;
    modInfo_t *pMod;
    uchar *cnfModName = NULL;
    int typeIdx;
    DEFiRet;

    pvals = nvlstGetParams(o->nvlst, &inppblk, NULL);
    if (pvals == NULL) {
        ABORT_FINALIZE(RS_RET_CONFIG_ERROR);
    }
    DBGPRINTF("input param blk after inputProcessCnf:\n");
    cnfparamsPrint(&inppblk, pvals);
    typeIdx = cnfparamGetIdx(&inppblk, "type");
    cnfModName = (uchar *)es_str2cstr(pvals[typeIdx].val.d.estr, NULL);
    if ((pMod = module.FindWithCnfName(loadConf, cnfModName, eMOD_IN)) == NULL) {
        LogError(0, RS_RET_MOD_UNKNOWN, "input module name '%s' is unknown", cnfModName);
        ABORT_FINALIZE(RS_RET_MOD_UNKNOWN);
    }
    if (pMod->mod.im.newInpInst == NULL) {
        LogError(0, RS_RET_MOD_NO_INPUT_STMT, "input module '%s' does not support input() statement", cnfModName);
        ABORT_FINALIZE(RS_RET_MOD_NO_INPUT_STMT);
    }
    iRet = pMod->mod.im.newInpInst(o->nvlst);
finalize_it:
    free(cnfModName);
    cnfparamvalsDestruct(pvals, &inppblk);
    RETiRet;
}

/* Process ratelimit() objects */
static rsRetVal initFunc_ratelimit(struct cnfobj *o) {
    struct cnfparamvals *pvals;
    int i;
    uchar *name = NULL;
    int interval = 0;
    int burst = 10000;
    int severity = -1; /* -1 means not set/all */
    uchar *policy = NULL;
    int policy_watch = 0;
    uchar *policy_watch_debounce = NULL;
    int per_source_enabled = 0;
    uchar *per_source_policy = NULL;
    uchar *per_source_key_tpl = NULL;
    int per_source_max_states = 0;
    int per_source_topn = 0;
    sbool has_inline_policy_params = 0;
    sbool has_legacy_per_source_params = 0;
    DEFiRet;

    pvals = nvlstGetParams(o->nvlst, &ratelimitpblk, NULL);
    if (pvals == NULL) {
        ABORT_FINALIZE(RS_RET_CONFIG_ERROR);
    }

    for (i = 0; i < ratelimitpblk.nParams; ++i) {
        if (!pvals[i].bUsed) continue;
        if (!strcmp(ratelimitpblk.descr[i].name, "name")) {
            CHKmalloc(name = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(ratelimitpblk.descr[i].name, "interval")) {
            interval = (int)pvals[i].val.d.n;
            has_inline_policy_params = 1;
        } else if (!strcmp(ratelimitpblk.descr[i].name, "burst")) {
            burst = (int)pvals[i].val.d.n;
            has_inline_policy_params = 1;
        } else if (!strcmp(ratelimitpblk.descr[i].name, "severity")) {
            severity = (int)pvals[i].val.d.n;
            has_inline_policy_params = 1;
        } else if (!strcmp(ratelimitpblk.descr[i].name, "policy")) {
            CHKmalloc(policy = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(ratelimitpblk.descr[i].name, "policyWatch")) {
            policy_watch = (int)pvals[i].val.d.n;
        } else if (!strcmp(ratelimitpblk.descr[i].name, "policyWatchDebounce")) {
            CHKmalloc(policy_watch_debounce = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(ratelimitpblk.descr[i].name, "perSource")) {
            per_source_enabled = (int)pvals[i].val.d.n;
            has_legacy_per_source_params = 1;
        } else if (!strcmp(ratelimitpblk.descr[i].name, "perSourcePolicy")) {
            CHKmalloc(per_source_policy = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
            has_legacy_per_source_params = 1;
        } else if (!strcmp(ratelimitpblk.descr[i].name, "perSourceKeyTpl")) {
            CHKmalloc(per_source_key_tpl = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
            has_legacy_per_source_params = 1;
        } else if (!strcmp(ratelimitpblk.descr[i].name, "perSourceMaxStates")) {
            per_source_max_states = (int)pvals[i].val.d.n;
            has_legacy_per_source_params = 1;
        } else if (!strcmp(ratelimitpblk.descr[i].name, "perSourceTopN")) {
            per_source_topn = (int)pvals[i].val.d.n;
            has_legacy_per_source_params = 1;
        }
    }

    if (per_source_policy != NULL && !per_source_enabled) {
        per_source_enabled = 1;
    }
    if (per_source_max_states < 0 || per_source_topn < 0) {
        LogError(0, RS_RET_CONFIG_ERROR, "ratelimit: perSourceMaxStates/perSourceTopN must be >= 0 for '%s'", name);
        ABORT_FINALIZE(RS_RET_CONFIG_ERROR);
    }

    if (interval < 0) {
        LogError(0, RS_RET_CONFIG_ERROR, "ratelimit: interval must be >= 0 for '%s'", name);
        ABORT_FINALIZE(RS_RET_CONFIG_ERROR);
    }
    if (burst < 0) {
        LogError(0, RS_RET_CONFIG_ERROR, "ratelimit: burst must be >= 0 for '%s'", name);
        ABORT_FINALIZE(RS_RET_CONFIG_ERROR);
    }

    CHKiRet(ratelimitAddConfig(loadConf, (char *)name, (unsigned)interval, (unsigned)burst, severity, (char *)policy,
                               policy_watch, (char *)policy_watch_debounce, per_source_enabled,
                               (char *)per_source_policy, (char *)per_source_key_tpl, (unsigned)per_source_max_states,
                               (unsigned)per_source_topn, has_inline_policy_params, has_legacy_per_source_params));

finalize_it:
    free(name);
    free(policy);
    free(policy_watch_debounce);
    free(per_source_policy);
    free(per_source_key_tpl);
    cnfparamvalsDestruct(pvals, &ratelimitpblk);
    RETiRet;
}

/*------------------------------ interface to flex/bison parser ------------------------------*/

void parser_warnmsg(const char *fmt, ...) {
    va_list ap;
    char errBuf[1024];

    va_start(ap, fmt);
    if (vsnprintf(errBuf, sizeof(errBuf), fmt, ap) == sizeof(errBuf)) errBuf[sizeof(errBuf) - 1] = '\0';
    LogMsg(0, RS_RET_CONF_PARSE_WARNING, LOG_WARNING, "warning during parsing file %s, on or before line %d: %s",
           cnfcurrfn, yylineno, errBuf);
    va_end(ap);
}

void parser_errmsg(const char *fmt, ...) {
    va_list ap;
    char errBuf[1024];

    va_start(ap, fmt);
    if (vsnprintf(errBuf, sizeof(errBuf), fmt, ap) == sizeof(errBuf)) errBuf[sizeof(errBuf) - 1] = '\0';
    if (cnfcurrfn == NULL) {
        LogError(0, RS_RET_CONF_PARSE_ERROR, "error during config processing: %s", errBuf);
    } else {
        LogError(0, RS_RET_CONF_PARSE_ERROR, "error during parsing file %s, on or before line %d: %s", cnfcurrfn,
                 yylineno, errBuf);
    }
    va_end(ap);
}

int yyerror(const char *s); /* we need this prototype to make compiler happy */
int yyerror(const char *s) {
    parser_errmsg("%s on token '%s'", s, yytext);
    return 0;
}
void ATTR_NONNULL() cnfDoObj(struct cnfobj *const o) {
    int bDestructObj = 1;
    int bChkUnuse = 1;
    assert(o != NULL);
    dbgprintf("cnf:global:obj: ");
    cnfobjPrint(o);

    /* We need to check for object disabling as early as here to cover most
     * of them at once and avoid needless initializations
     * - jvymazal 2020-02-12
     */
    if (nvlstChkDisabled(o->nvlst)) {
        dbgprintf("object disabled by configuration\n");
        return;
    }

    if (rsconfTranslateEnabled()) {
        rsconfTranslateCaptureObj(o, cnfcurrfn, yylineno);
    }
    reloadDescNoteObj(loadConf, o);

    switch (o->objType) {
        case CNFOBJ_GLOBAL:
            glblProcessCnf(o);
            break;
        case CNFOBJ_TIMEZONE:
            glblProcessTimezone(o);
            break;
        case CNFOBJ_MAINQ:
            qqueue_note_local_config_intent(o->nvlst);
            glblProcessMainQCnf(o);
            bDestructObj = 0;
            break;
        case CNFOBJ_MODULE:
            if (modulesProcessCnf(o) != RS_RET_OK) loadConf->globals.bInputDeclarationFailed = 1;
            break;
        case CNFOBJ_INPUT:
            if (inputProcessCnf(o) != RS_RET_OK) loadConf->globals.bInputDeclarationFailed = 1;
            break;
        case CNFOBJ_LOOKUP_TABLE:
            lookupTableDefProcessCnf(o);
            break;
        case CNFOBJ_DYN_STATS:
            dynstats_processCnf(o);
            break;
        case CNFOBJ_PERCTILE_STATS:
            perctile_processCnf(o);
            break;
        case CNFOBJ_PARSER:
            loadConf->local_custom_parser = 1;
            parserProcessCnf(o);
            break;
        case CNFOBJ_RATELIMIT:
            initFunc_ratelimit(o);
            break;
        case CNFOBJ_TPL:
            if (tplProcessCnf(o) != RS_RET_OK) parser_errmsg("error processing template object");
            break;
        case CNFOBJ_RULESET:
            qqueue_note_local_config_intent(o->nvlst);
            rulesetProcessCnf(o);
            break;
        case CNFOBJ_PROPERTY:
        case CNFOBJ_CONSTANT:
            /* these types are processed at a later stage */
            bChkUnuse = 0;
            break;
        case CNFOBJ_ACTION:
        default:
            dbgprintf("cnfDoObj program error: unexpected object type %u\n", o->objType);
            break;
    }
    if (bDestructObj) {
        if (bChkUnuse) nvlstChkUnused(o->nvlst);
        cnfobjDestruct(o);
    }
}

void cnfDoScript(struct cnfstmt *script) {
    if (rsconfTranslateEnabled()) {
        rsconfTranslateCaptureScript(script, cnfcurrfn, yylineno);
    }
    dbgprintf("cnf:global:script\n");
    ruleset.AddScript(ruleset.GetCurrent(loadConf), script);
}

void cnfDoCfsysline(char *ln) {
    if (rsconfTranslateEnabled()) {
        rsconfTranslateAddUnsupported(cnfcurrfn, yylineno, "legacy $-directive '%s' is not supported by the translator",
                                      ln);
    }
    DBGPRINTF("cnf:global:cfsysline: %s\n", ln);
    if (!glblPermitLegacyConfigDirective(loadConf, ln)) {
        free(ln);
        return;
    }
    reloadDescNoteLegacy(loadConf, ln);
    /* the legacy system needs the "$" stripped */
    conf.cfsysline((uchar *)ln + 1);
    free(ln);
}

void cnfDoBSDTag(char *ln) {
    if (rsconfTranslateEnabled()) {
        rsconfTranslateAddUnsupported(cnfcurrfn, yylineno,
                                      "BSD-style tag block '%s' is not supported by the translator", ln);
    }
    DBGPRINTF("cnf:global:BSD tag: %s\n", ln);
    LogError(0, RS_RET_BSD_BLOCKS_UNSUPPORTED,
             "BSD-style blocks are no longer supported in rsyslog, "
             "see https://www.rsyslog.com/g/BSD for details and a "
             "solution (Block '%s')",
             ln);
    free(ln);
}

void cnfDoBSDHost(char *ln) {
    if (rsconfTranslateEnabled()) {
        rsconfTranslateAddUnsupported(cnfcurrfn, yylineno,
                                      "BSD-style host block '%s' is not supported by the translator", ln);
    }
    DBGPRINTF("cnf:global:BSD host: %s\n", ln);
    LogError(0, RS_RET_BSD_BLOCKS_UNSUPPORTED,
             "BSD-style blocks are no longer supported in rsyslog, "
             "see https://www.rsyslog.com/g/BSD for details and a "
             "solution (Block '%s')",
             ln);
    free(ln);
}
/*------------------------------ end interface to flex/bison parser ------------------------------*/


/* drop to specified group
 * Returns RS_RET_ERR_DROP_PRIV if the requested group privileges cannot be set.
 */
static rsRetVal doDropPrivGid(rsconf_t *cnf) {
    int res;
    uchar szBuf[1024];
    DEFiRet;

    if (!cnf->globals.gidDropPrivKeepSupplemental) {
        res = setgroups(0, NULL); /* remove all supplemental group IDs */
        if (res) {
            LogError(errno, RS_RET_ERR_DROP_PRIV,
                     "could not remove supplemental group IDs via setgroups(): missing CAP_SETGID or insufficient "
                     "privilege");
            ABORT_FINALIZE(RS_RET_ERR_DROP_PRIV);
        }
        DBGPRINTF("setgroups(0, NULL): %d\n", res);
    }
    res = setgid(cnf->globals.gidDropPriv);
    if (res) {
        LogError(errno, RS_RET_ERR_DROP_PRIV,
                 "could not set requested group id %d via setgid(): missing CAP_SETGID or insufficient privilege",
                 cnf->globals.gidDropPriv);
        ABORT_FINALIZE(RS_RET_ERR_DROP_PRIV);
    }

    DBGPRINTF("setgid(%d): %d\n", cnf->globals.gidDropPriv, res);
    snprintf((char *)szBuf, sizeof(szBuf), "rsyslogd's groupid changed to %d", cnf->globals.gidDropPriv);
    logmsgInternal(NO_ERRCODE, LOG_SYSLOG | LOG_INFO, szBuf, 0);
finalize_it:
    RETiRet;
}


/* drop to specified user
 * Returns RS_RET_ERR_DROP_PRIV if the requested user privileges cannot be set.
 */
static rsRetVal doDropPrivUid(rsconf_t *cnf) {
    int res;
    uchar szBuf[1024];
    struct passwd *pw;
    gid_t gid;
    DEFiRet;

    /* Try to set appropriate supplementary groups for this user.
     * Failure is not fatal.
     */
    pw = getpwuid(cnf->globals.uidDropPriv);
    if (pw) {
        gid = getgid();
        res = initgroups(pw->pw_name, gid);
        if (res) {
            LogError(errno, RS_RET_ERR_DROP_PRIV,
                     "could not initialize supplemental groups for user id %d via initgroups(): missing CAP_SETGID or "
                     "insufficient privilege",
                     cnf->globals.uidDropPriv);
        }
        DBGPRINTF("initgroups(%s, %ld): %d\n", pw->pw_name, (long)gid, res);
    } else {
        LogError(errno, NO_ERRCODE, "could not get username for userid '%d'", cnf->globals.uidDropPriv);
    }

    res = setuid(cnf->globals.uidDropPriv);
    if (res) {
        LogError(errno, RS_RET_ERR_DROP_PRIV,
                 "could not set requested user id %d via setuid(): missing CAP_SETUID or insufficient privilege",
                 cnf->globals.uidDropPriv);
        ABORT_FINALIZE(RS_RET_ERR_DROP_PRIV);
    }

    DBGPRINTF("setuid(%d): %d\n", cnf->globals.uidDropPriv, res);
    snprintf((char *)szBuf, sizeof(szBuf), "rsyslogd's userid changed to %d", cnf->globals.uidDropPriv);
    logmsgInternal(NO_ERRCODE, LOG_SYSLOG | LOG_INFO, szBuf, 0);

finalize_it:
    RETiRet;
}


/* drop privileges. This will drop to the configured privileges, if
 * set by the user. After this method has been executed, the previous
 * privileges can no be re-gained.
 */
static rsRetVal dropPrivileges(rsconf_t *cnf) {
    DEFiRet;

    if (cnf->globals.gidDropPriv != 0) {
        CHKiRet(doDropPrivGid(cnf));
        DBGPRINTF("group privileges have been dropped to gid %u\n", (unsigned)cnf->globals.gidDropPriv);
    }

    if (cnf->globals.uidDropPriv != 0) {
        CHKiRet(doDropPrivUid(cnf));
        DBGPRINTF("user privileges have been dropped to uid %u\n", (unsigned)cnf->globals.uidDropPriv);
    }

finalize_it:
    RETiRet;
}


/* tell the rsysog core (including ourselfs) that the config load is done and
 * we need to prepare to move over to activate mode.
 */
static inline rsRetVal tellCoreConfigLoadDone(void) {
    DBGPRINTF("telling rsyslog core that config load for %p is done\n", loadConf);
    return glblDoneLoadCnf();
}


/* Tell input modules that the config parsing stage is over.  */
static rsRetVal tellModulesConfigLoadDone(void) {
    cfgmodules_etry_t *node;

    DBGPRINTF("telling modules that config load for %p is done\n", loadConf);
    node = module.GetNxtCnfType(loadConf, NULL, eMOD_ANY);
    while (node != NULL) {
        DBGPRINTF("beginCnfLoad(%p) for module '%s'\n", node->pMod->beginCnfLoad, node->pMod->pszName);
        if (node->pMod->beginCnfLoad != NULL) {
            DBGPRINTF("calling endCnfLoad() for module '%s'\n", node->pMod->pszName);
            node->pMod->endCnfLoad(node->modCnf);
        }
        node = module.GetNxtCnfType(loadConf, node, eMOD_ANY);  // loadConf -> runConf
    }

    return RS_RET_OK; /* intentional: we do not care about module errors */
}


/* Tell input modules to verify config object */
static rsRetVal tellModulesCheckConfig(void) {
    cfgmodules_etry_t *node;
    rsRetVal localRet;
    rsRetVal firstFailure = RS_RET_OK;

    DBGPRINTF("telling modules to check config %p\n", loadConf);
    node = module.GetNxtCnfType(loadConf, NULL, eMOD_ANY);
    while (node != NULL) {
        if (node->pMod->beginCnfLoad != NULL) {
            localRet = node->pMod->checkCnf(node->modCnf);
            DBGPRINTF("module %s tells us config can %sbe activated\n", node->pMod->pszName,
                      (localRet == RS_RET_OK) ? "" : "NOT ");
            if (localRet == RS_RET_OK) {
                node->canActivate = 1;
            } else {
                node->canActivate = 0;
                if (node->pMod->eType == eMOD_IN && firstFailure == RS_RET_OK) firstFailure = localRet;
            }
        }
        node = module.GetNxtCnfType(loadConf, node, eMOD_ANY);  // runConf -> loadConf
    }

    if (loadConf->globals.bRequireAllInputs && loadConf->globals.bInputDeclarationFailed) return RS_RET_CONFIG_ERROR;
    if (loadConf->globals.bRequireAllInputs && loadConf->globals.bInputRulesetMissing) return RS_RET_NOT_FOUND;
    return loadConf->globals.bRequireAllInputs ? firstFailure : RS_RET_OK;
}

/* verify parser instances after full config load */
static rsRetVal checkParserInstances(void) {
    parserList_t *node;
    rsRetVal localRet;
    DEFiRet;

    node = loadConf->parsers.pParsLstRoot;
    while (node != NULL) {
        if (node->pParser->pModule->mod.pm.checkParserInst != NULL) {
            localRet = node->pParser->pModule->mod.pm.checkParserInst(node->pParser->pInst);
            if (localRet != RS_RET_OK) {
                iRet = localRet;
                break;
            }
        }
        node = node->pNext;
    }

    RETiRet;
}


/* Tell modules to activate current running config (pre privilege drop) */
static rsRetVal tellModulesActivateConfigPrePrivDrop(void) {
    cfgmodules_etry_t *node;
    rsRetVal localRet;

    DBGPRINTF("telling modules to activate config (before dropping privs) %p\n", runConf);
    node = module.GetNxtCnfType(runConf, NULL, eMOD_ANY);
    while (node != NULL) {
        if (node->pMod->beginCnfLoad != NULL && node->pMod->activateCnfPrePrivDrop != NULL && node->canActivate) {
            DBGPRINTF("pre priv drop activating config %p for module %s\n", runConf, node->pMod->pszName);
            localRet = node->pMod->activateCnfPrePrivDrop(node->modCnf);
            if (localRet != RS_RET_OK) {
                LogError(0, localRet, "activation of module %s failed", node->pMod->pszName);
                node->canActivate = 0; /* in a sense, could not activate... */
                if (runConf->globals.bAbortOnUncleanConfig ||
                    (runConf->globals.bRequireAllInputs && node->pMod->eType == eMOD_IN))
                    return localRet;
            }
        }
        node = module.GetNxtCnfType(runConf, node, eMOD_ANY);
    }

    /* Compatibility mode may continue after a module failed to activate. */
    return RS_RET_OK;
}


/* Tell modules to activate current running config */
static rsRetVal tellModulesActivateConfig(void) {
    cfgmodules_etry_t *node;
    rsRetVal localRet;

    DBGPRINTF("telling modules to activate config %p\n", runConf);
    node = module.GetNxtCnfType(runConf, NULL, eMOD_ANY);
    while (node != NULL) {
        if (node->pMod->beginCnfLoad != NULL && node->canActivate) {
            DBGPRINTF("activating config %p for module %s\n", runConf, node->pMod->pszName);
            localRet = node->pMod->activateCnf(node->modCnf);
            if (localRet != RS_RET_OK) {
                LogError(0, localRet, "activation of module %s failed", node->pMod->pszName);
                node->canActivate = 0; /* in a sense, could not activate... */
                if (runConf->globals.bRequireAllInputs && node->pMod->eType == eMOD_IN) return localRet;
            }
        }
        node = module.GetNxtCnfType(runConf, node, eMOD_ANY);
    }

    return RS_RET_OK; /* best-effort mode keeps other modules running */
}


/* Actually run the input modules.  This happens after privileges are dropped,
 * if that is requested.
 */
static rsRetVal runInputModules(void) {
    cfgmodules_etry_t *node;
    int bNeedsCancel;
    rsRetVal localRet;

    node = module.GetNxtCnfType(runConf, NULL, eMOD_IN);
    while (node != NULL) {
        if (node->canRun) {
            bNeedsCancel =
                (node->pMod->isCompatibleWithFeature(sFEATURENonCancelInputTermination) == RS_RET_OK) ? 0 : 1;
            DBGPRINTF("running module %s with config %p, term mode: %s\n", node->pMod->pszName, node,
                      bNeedsCancel ? "cancel" : "cooperative/SIGTTIN");
            localRet = thrdCreate(node->pMod->mod.im.runInput, node->pMod->mod.im.afterRun, bNeedsCancel,
                                  (node->pMod->cnfName == NULL) ? node->pMod->pszName : node->pMod->cnfName);
            if (localRet != RS_RET_OK && runConf->globals.bRequireAllInputs) {
                LogError(0, localRet, "input module %s could not start its worker thread", node->pMod->pszName);
                return localRet;
            }
        }
        node = module.GetNxtCnfType(runConf, node, eMOD_IN);
    }

    return RS_RET_OK; /* intentional: we do not care about module errors */
}


/* Make the modules check if they are ready to start.
 */
static rsRetVal startInputModules(void) {
    DEFiRet;
    cfgmodules_etry_t *node;
    rsRetVal firstFailure = RS_RET_OK;

    node = module.GetNxtCnfType(runConf, NULL, eMOD_IN);
    while (node != NULL) {
        if (node->canActivate) {
            iRet = node->pMod->mod.im.willRun();
            node->canRun = (iRet == RS_RET_OK);
            if (!node->canRun) {
                DBGPRINTF("module %s will not run, iRet %d\n", node->pMod->pszName, iRet);
                LogError(0, iRet, "input module %s will not run", node->pMod->pszName);
                if (firstFailure == RS_RET_OK) firstFailure = iRet;
            }
        } else {
            node->canRun = 0;
        }
        node = module.GetNxtCnfType(runConf, node, eMOD_IN);
    }

    return runConf->globals.bRequireAllInputs ? firstFailure : RS_RET_OK;
}

/* load the main queue */
static rsRetVal loadMainQueue(void) {
    DEFiRet;
    struct cnfobj *mainqCnfObj;

    mainqCnfObj = glbl.GetmainqCnfObj();
    DBGPRINTF("loadMainQueue: mainq cnf obj ptr is %p\n", mainqCnfObj);
    /* create message queue */
    iRet = createMainQueue(&loadConf->pMsgQueue, UCHAR_CONSTANT("main Q"),
                           (mainqCnfObj == NULL) ? NULL : mainqCnfObj->nvlst);
    if (iRet != RS_RET_OK) {
        /* no queue is fatal, we need to give up in that case... */
        fprintf(stderr, "fatal error %d: could not create message queue - rsyslogd can not run!\n", iRet);
        FINALIZE;
    }
finalize_it:
    glblDestructMainqCnfObj();
    RETiRet;
}

/* activate the main queue */
static rsRetVal activateMainQueue(void) {
    DEFiRet;

    DBGPRINTF("activateMainQueue: will try to activate main queue %p\n", runConf->pMsgQueue);

    iRet = startMainQueue(runConf->pMsgQueue);
    if (iRet != RS_RET_OK) {
        /* no queue is fatal, we need to give up in that case... */
        fprintf(stderr, "fatal error %d: could not create message queue - rsyslogd can not run!\n", iRet);
        FINALIZE;
    }

    if (runConf->globals.mainQ.MainMsgQueType == QUEUETYPE_DIRECT) {
        PREFER_STORE_0_TO_INT(&bHaveMainQueue);
    } else {
        PREFER_STORE_1_TO_INT(&bHaveMainQueue);
    }
    DBGPRINTF("Main processing queue is initialized and running\n");
finalize_it:
    RETiRet;
}


/* set the processes umask (upon configuration request) */
static inline rsRetVal setUmask(int iUmask) {
    if (iUmask != -1) {
        umask(iUmask);
        DBGPRINTF("umask set to 0%3.3o.\n", iUmask);
    }

    return RS_RET_OK;
}

/* Activate an already-loaded configuration. The configuration will become
 * the new running conf (if successful). This must only be called once per
 * process: activation is not transactional (runConf is switched first, later
 * steps can fail without rollback) and it drops privileges. Configuration
 * reload must not be built on calling activate() a second time.
 * Begun 2011-04-20, rgerhards
 */
static rsRetVal activate(rsconf_t *cnf) {
    DEFiRet;

    assert(runConf == NULL);
    /* at this point, we "switch" over to the running conf */
    runConf = cnf;
    loadConf = NULL;
#if 0 /* currently the DAG is not supported -- code missing! */
	/* TODO: re-enable this functionality some time later! */
	/* check if we need to generate a config DAG and, if so, do that */
	if(ourConf->globals.pszConfDAGFile != NULL)
		generateConfigDAG(ourConf->globals.pszConfDAGFile);
#endif
    setUmask(cnf->globals.umask);
    if (cnf->globals.iMaxOpenFiles > 0) {
        CHKiRet(glblSetMaxOpenFiles(NULL, cnf->globals.iMaxOpenFiles));
    }

    /* the output part and the queue is now ready to run. So it is a good time
     * to initialize the inputs. Please note that the net code above should be
     * shuffled to down here once we have everything in input modules.
     * rgerhards, 2007-12-14
     * NOTE: as of 2009-06-29, the input modules are initialized, but not yet run.
     * Keep in mind. though, that the outputs already run if the queue was
     * persisted to disk. -- rgerhards
     */
    CHKiRet(tellModulesActivateConfigPrePrivDrop());

    CHKiRet(dropPrivileges(cnf));

    lookupActivateConf();
    CHKiRet(tellModulesActivateConfig());
    CHKiRet(startInputModules());
    CHKiRet(activateActions());
    CHKiRet(activateRulesetQueues());
    CHKiRet(activateMainQueue());
    ruleset_activate_local_graph(cnf);
    /* finally let the inputs run... */
    CHKiRet(runInputModules());
    qqueueDoneLoadCnf(cnf); /* we no longer need config-load-only data structures */

    dbgprintf("configuration %p activated\n", cnf);

finalize_it:
    RETiRet;
}


/* -------------------- some legacy config handlers --------------------
 * TODO: move to conf.c?
 */

/* legacy config system: set the action resume interval */
/* Set while this thread performs a detached load (see rsconf_s::bDetached).
 * Thread-local so that other threads, which may construct objects while the
 * load runs, are never affected.
 */
static __thread sbool detachedLoadActive = 0;

int rsconfLoadIsDetached(void) {
    return detachedLoadActive;
}

/* add a name to a name list of the detached config being loaded, once.
 * Out of memory only loses the note.
 */
static void noteDetachedName(char ***const pArr, int *const pN, const char *const name) {
    char **newArr;

    for (int i = 0; i < *pN; ++i) {
        if (!strcmp((*pArr)[i], name)) return;
    }
    newArr = realloc(*pArr, (*pN + 1) * sizeof(char *));
    if (newArr == NULL) return;
    *pArr = newArr;
    if ((newArr[*pN] = strdup(name)) != NULL) ++*pN;
}

/* record that a process-wide setting was given in a detached config but not
 * applied.
 */
void rsconfNoteSkippedProcSetting(const char *const name) {
    if (loadConf == NULL || !detachedLoadActive) return;
    noteDetachedName(&loadConf->skippedProcSettings, &loadConf->nSkippedProcSettings, name);
    DBGPRINTF("detached config load: process-wide setting '%s' not applied\n", name);
}

/* record that a detached config uses a module that cannot be loaded again
 * while rsyslog runs (no sFEATURERepeatableConfigLoad).
 */
void rsconfNoteRefusedModule(const char *const name) {
    if (loadConf == NULL || !detachedLoadActive) return;
    noteDetachedName(&loadConf->refusedModules, &loadConf->nRefusedModules, name);
}

/* $ActionResumeInterval is a load-time default for the actions that follow
 * it, not a process-wide setting, so detached loads apply it as well.
 */
static rsRetVal setActionResumeInterval(void __attribute__((unused)) * pVal, int iNewVal) {
    return actionSetGlobalResumeInterval(iNewVal);
}


/* set the processes max number of files immediately for legacy $MaxOpenFiles
 * configs.
 */
static rsRetVal setMaxFiles(void *pVal, int iFiles) {
    if (detachedLoadActive) {
        rsconfNoteSkippedProcSetting("$MaxOpenFiles");
        return RS_RET_OK;
    }
    return glblSetMaxOpenFiles(pVal, iFiles);
}


/* Switch the default ruleset (that, what servcies bind to if nothing specific
 * is specified).
 * rgerhards, 2009-06-12
 */
static rsRetVal setDefaultRuleset(void __attribute__((unused)) * pVal, uchar *pszName) {
    DEFiRet;

    CHKiRet(ruleset.SetDefaultRuleset(loadConf, pszName));

finalize_it:
    free(pszName); /* no longer needed */
    RETiRet;
}


/* Switch to either an already existing rule set or start a new one. The
 * named rule set becomes the new "current" rule set (what means that new
 * actions are added to it).
 * rgerhards, 2009-06-12
 */
static rsRetVal setCurrRuleset(void __attribute__((unused)) * pVal, uchar *pszName) {
    ruleset_t *pRuleset;
    rsRetVal localRet;
    DEFiRet;

    localRet = ruleset.SetCurrRuleset(loadConf, pszName);

    if (localRet == RS_RET_NOT_FOUND) {
        DBGPRINTF("begin new current rule set '%s'\n", pszName);
        CHKiRet(ruleset.Construct(&pRuleset));
        CHKiRet(ruleset.SetName(pRuleset, pszName));
        CHKiRet(ruleset.ConstructFinalize(loadConf, pRuleset));
        rulesetSetCurrRulesetPtr(pRuleset);
    } else {
        ABORT_FINALIZE(localRet);
    }

finalize_it:
    free(pszName); /* no longer needed */
    RETiRet;
}


/* set the main message queue mode
 * rgerhards, 2008-01-03
 */
static rsRetVal setMainMsgQueType(void __attribute__((unused)) * pVal, uchar *pszType) {
    DEFiRet;

    if (!strcasecmp((char *)pszType, "fixedarray")) {
        loadConf->globals.mainQ.MainMsgQueType = QUEUETYPE_FIXED_ARRAY;
        DBGPRINTF("main message queue type set to FIXED_ARRAY\n");
    } else if (!strcasecmp((char *)pszType, "linkedlist")) {
        loadConf->globals.mainQ.MainMsgQueType = QUEUETYPE_LINKEDLIST;
        DBGPRINTF("main message queue type set to LINKEDLIST\n");
    } else if (!strcasecmp((char *)pszType, "disk")) {
        loadConf->globals.mainQ.MainMsgQueType = QUEUETYPE_DISK;
        DBGPRINTF("main message queue type set to DISK\n");
    } else if (!strcasecmp((char *)pszType, "segmenteddisk")) {
        loadConf->globals.mainQ.MainMsgQueType = QUEUETYPE_SEGMENTED_DISK;
        DBGPRINTF("main message queue type set to SEGMENTED_DISK\n");
    } else if (!strcasecmp((char *)pszType, "direct")) {
        loadConf->globals.mainQ.MainMsgQueType = QUEUETYPE_DIRECT;
        DBGPRINTF("main message queue type set to DIRECT (no queueing at all)\n");
    } else {
        LogError(0, RS_RET_INVALID_PARAMS, "unknown mainmessagequeuetype parameter: %s", (char *)pszType);
        iRet = RS_RET_INVALID_PARAMS;
    }
    free(pszType); /* no longer needed */

    RETiRet;
}


/* -------------------- end legacy config handlers -------------------- */


/* legacy config system: reset config variables to default values.  */
static rsRetVal resetConfigVariables(uchar __attribute__((unused)) * pp, void __attribute__((unused)) * pVal) {
    free(loadConf->globals.mainQ.pszMainMsgQFName);
    freeActionNames(loadConf);

    /* this is a fact about objects that are already loaded, not a setting */
    const int bStrictWouldReject = loadConf->globals.bStrictWouldReject;
    cnfSetDefaults(loadConf);
    loadConf->globals.bStrictWouldReject = bStrictWouldReject;

    return RS_RET_OK;
}


/* legacy config system: set the action resume interval */
static rsRetVal setModDir(void __attribute__((unused)) * pVal, uchar *pszNewVal) {
    DEFiRet;
    if (detachedLoadActive) {
        rsconfNoteSkippedProcSetting("$ModDir");
    } else {
        iRet = module.SetModDir(pszNewVal);
    }
    free(pszNewVal);
    RETiRet;
}


/* "load" a build in module and register it for the current load config */
/* Built-in modules are initialised once per process. Every config that is
 * loaded gets them added to its own module list, in registration order.
 */
#define MAX_BUILTIN_MODS 16
static modInfo_t *builtinMods[MAX_BUILTIN_MODS];
static int nBuiltinMods = 0;

static rsRetVal regBuildInModule(rsRetVal (*modInit)(), uchar *name, void *pModHdlr) {
    modInfo_t *pMod;
    DEFiRet;
    assert(nBuiltinMods < MAX_BUILTIN_MODS);
    CHKiRet(module.doModInit(modInit, name, pModHdlr, &pMod));
    builtinMods[nBuiltinMods++] = pMod;
finalize_it:
    RETiRet;
}


/* add all built-in modules to the config being loaded */
static rsRetVal addBuildInModsToCnf(void) {
    cfgmodules_etry_t *pNew;
    cfgmodules_etry_t *pLast;
    DEFiRet;
    for (int i = 0; i < nBuiltinMods; ++i) {
        pNew = NULL;
        CHKiRet(readyModForCnf(builtinMods[i], &pNew, &pLast));
        if (pNew != NULL) addModToCnfList(&pNew, pLast);
    }
finalize_it:
    RETiRet;
}


/* load build-in modules
 * very first version begun on 2007-07-23 by rgerhards
 * The modules themselves are initialised only on the first call. On every
 * call, they are added to the config being loaded, and the default parser
 * set of that config is populated.
 */
static rsRetVal loadBuildInModules(void) {
    static sbool bInitDone = 0;
    DEFiRet;

    if (!bInitDone) {
        CHKiRet(regBuildInModule(modInitFile, UCHAR_CONSTANT("builtin:omfile"), NULL));
        CHKiRet(regBuildInModule(modInitPipe, UCHAR_CONSTANT("builtin:ompipe"), NULL));
        CHKiRet(regBuildInModule(modInitShell, UCHAR_CONSTANT("builtin-shell"), NULL));
        CHKiRet(regBuildInModule(modInitDiscard, UCHAR_CONSTANT("builtin:omdiscard"), NULL));
#ifdef SYSLOG_INET
        CHKiRet(regBuildInModule(modInitFwd, UCHAR_CONSTANT("builtin:omfwd"), NULL));
#endif

        /* dirty, but this must be for the time being: the usrmsg module must always be
         * loaded as last module. This is because it processes any type of action selector.
         * If we load it before other modules, these others will never have a chance of
         * working with the config file. We may change that implementation so that a user name
         * must start with an alnum, that would definitely help (but would it break backwards
         * compatibility?). * rgerhards, 2007-07-23
         * User names now must begin with:
         *   [a-zA-Z0-9_.]
         */
        CHKiRet(regBuildInModule(modInitUsrMsg, (uchar *)"builtin:omusrmsg", NULL));

        /* load build-in parser modules */
        CHKiRet(regBuildInModule(modInitpmrfc5424, UCHAR_CONSTANT("builtin:pmrfc5424"), NULL));
        CHKiRet(regBuildInModule(modInitpmrfc3164, UCHAR_CONSTANT("builtin:pmrfc3164"), NULL));

        /* load build-in strgen modules */
        CHKiRet(regBuildInModule(modInitsmfile, UCHAR_CONSTANT("builtin:smfile"), NULL));
        CHKiRet(regBuildInModule(modInitsmtradfile, UCHAR_CONSTANT("builtin:smtradfile"), NULL));
        CHKiRet(regBuildInModule(modInitsmfwd, UCHAR_CONSTANT("builtin:smfwd"), NULL));
        CHKiRet(regBuildInModule(modInitsmtradfwd, UCHAR_CONSTANT("builtin:smtradfwd"), NULL));
        bInitDone = 1;
    }

    /* parameters of built-in modules may be set once per config */
    for (int i = 0; i < nBuiltinMods; ++i) builtinMods[i]->bSetModCnfCalled = 0;
    CHKiRet(addBuildInModsToCnf());

    /* and set default parser modules. Order is *very* important, legacy
     * (3164) parser needs to go last! */
    CHKiRet(parser.AddDfltParser(UCHAR_CONSTANT("rsyslog.rfc5424")));
    CHKiRet(parser.AddDfltParser(UCHAR_CONSTANT("rsyslog.rfc3164")));

finalize_it:
    if (iRet != RS_RET_OK) {
        /* we need to do fprintf, as we do not yet have an error reporting system
         * in place.
         */
        fprintf(stderr, "fatal error: could not activate built-in modules. Error code %d.\n", iRet);
    }
    RETiRet;
}


/* Register the legacy ($-directive) handlers that rsconf owns.
 * This is done only once per process. Handlers for settings that live in
 * rsconf_t are registered by offset (regCfSysLineHdlrConf), so they always
 * write into the config that is currently being loaded. All other handlers
 * either touch process-wide state or resolve loadConf when they are called.
 */
static rsRetVal regLegacyConfHdlrs(void) {
    static sbool bRegistered = 0;
    DEFiRet;

    if (bRegistered) FINALIZE;

    CHKiRet(regCfSysLineHdlr((uchar *)"sleep", 0, eCmdHdlrGoneAway, NULL, NULL, NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"logrsyslogstatusmessages", 0, eCmdHdlrBinary, NULL,
                                 offsetof(rsconf_t, globals.bLogStatusMsgs), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"errormessagestostderr", 0, eCmdHdlrBinary, NULL,
                                 offsetof(rsconf_t, globals.bErrMsgToStderr), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"abortonuncleanconfig", 0, eCmdHdlrBinary, NULL,
                                 offsetof(rsconf_t, globals.bAbortOnUncleanConfig), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"repeatedmsgreduction", 0, eCmdHdlrBinary, NULL,
                                 offsetof(rsconf_t, globals.bReduceRepeatMsgs), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"debugprinttemplatelist", 0, eCmdHdlrBinary, NULL,
                                 offsetof(rsconf_t, globals.bDebugPrintTemplateList), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"debugprintmodulelist", 0, eCmdHdlrBinary, NULL,
                                 offsetof(rsconf_t, globals.bDebugPrintModuleList), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"debugprintcfsyslinehandlerlist", 0, eCmdHdlrBinary, NULL,
                                 offsetof(rsconf_t, globals.bDebugPrintCfSysLineHandlerList), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"privdroptouser", 0, eCmdHdlrUID, NULL,
                                 offsetof(rsconf_t, globals.uidDropPriv), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"privdroptouserid", 0, eCmdHdlrInt, NULL,
                                 offsetof(rsconf_t, globals.uidDropPriv), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"privdroptogroup", 0, eCmdHdlrGID, NULL,
                                 offsetof(rsconf_t, globals.gidDropPriv), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"privdroptogroupid", 0, eCmdHdlrInt, NULL,
                                 offsetof(rsconf_t, globals.gidDropPriv), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"generateconfiggraph", 0, eCmdHdlrGetWord, NULL,
                                 offsetof(rsconf_t, globals.pszConfDAGFile), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"umask", 0, eCmdHdlrFileCreateMode, NULL, offsetof(rsconf_t, globals.umask),
                                 NULL));
    CHKiRet(regCfSysLineHdlr((uchar *)"maxopenfiles", 0, eCmdHdlrInt, setMaxFiles, NULL, NULL));

    CHKiRet(regCfSysLineHdlr((uchar *)"actionresumeinterval", 0, eCmdHdlrInt, setActionResumeInterval, NULL, NULL));
    CHKiRet(regCfSysLineHdlr((uchar *)"modload", 0, eCmdHdlrCustomHandler, conf.doModLoad, NULL, NULL));
    CHKiRet(regCfSysLineHdlr((uchar *)"defaultruleset", 0, eCmdHdlrGetWord, setDefaultRuleset, NULL, NULL));
    CHKiRet(regCfSysLineHdlr((uchar *)"ruleset", 0, eCmdHdlrGetWord, setCurrRuleset, NULL, NULL));

    /* handler for "larger" config statements (tie into legacy conf system) */
    CHKiRet(
        regCfSysLineHdlr((uchar *)"template", 0, eCmdHdlrCustomHandler, conf.doNameLine, (void *)DIR_TEMPLATE, NULL));
    CHKiRet(regCfSysLineHdlr((uchar *)"outchannel", 0, eCmdHdlrCustomHandler, conf.doNameLine, (void *)DIR_OUTCHANNEL,
                             NULL));
    CHKiRet(regCfSysLineHdlr((uchar *)"allowedsender", 0, eCmdHdlrCustomHandler, conf.doNameLine,
                             (void *)DIR_ALLOWEDSENDER, NULL));

    /* the following are parameters for the main message queue. I have the
     * strong feeling that this needs to go to a different space, but that
     * feeling may be wrong - we'll see how things evolve.
     * rgerhards, 2011-04-21
     */
    CHKiRet(regCfSysLineHdlrConf((uchar *)"mainmsgqueuefilename", 0, eCmdHdlrGetWord, NULL,
                                 offsetof(rsconf_t, globals.mainQ.pszMainMsgQFName), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"mainmsgqueuesize", 0, eCmdHdlrInt, NULL,
                                 offsetof(rsconf_t, globals.mainQ.iMainMsgQueueSize), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"mainmsgqueuehighwatermark", 0, eCmdHdlrInt, NULL,
                                 offsetof(rsconf_t, globals.mainQ.iMainMsgQHighWtrMark), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"mainmsgqueuelowwatermark", 0, eCmdHdlrInt, NULL,
                                 offsetof(rsconf_t, globals.mainQ.iMainMsgQLowWtrMark), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"mainmsgqueuediscardmark", 0, eCmdHdlrInt, NULL,
                                 offsetof(rsconf_t, globals.mainQ.iMainMsgQDiscardMark), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"mainmsgqueuediscardseverity", 0, eCmdHdlrSeverity, NULL,
                                 offsetof(rsconf_t, globals.mainQ.iMainMsgQDiscardSeverity), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"mainmsgqueuecheckpointinterval", 0, eCmdHdlrInt, NULL,
                                 offsetof(rsconf_t, globals.mainQ.iMainMsgQPersistUpdCnt), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"mainmsgqueuesyncqueuefiles", 0, eCmdHdlrBinary, NULL,
                                 offsetof(rsconf_t, globals.mainQ.bMainMsgQSyncQeueFiles), NULL));
    CHKiRet(regCfSysLineHdlr((uchar *)"mainmsgqueuetype", 0, eCmdHdlrGetWord, setMainMsgQueType, NULL, NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"mainmsgqueueworkerthreads", 0, eCmdHdlrPositiveInt, NULL,
                                 offsetof(rsconf_t, globals.mainQ.iMainMsgQueueNumWorkers), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"mainmsgqueuetimeoutshutdown", 0, eCmdHdlrInt, NULL,
                                 offsetof(rsconf_t, globals.mainQ.iMainMsgQtoQShutdown), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"mainmsgqueuetimeoutactioncompletion", 0, eCmdHdlrInt, NULL,
                                 offsetof(rsconf_t, globals.mainQ.iMainMsgQtoActShutdown), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"mainmsgqueuetimeoutenqueue", 0, eCmdHdlrInt, NULL,
                                 offsetof(rsconf_t, globals.mainQ.iMainMsgQtoEnq), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"mainmsgqueueworkertimeoutthreadshutdown", 0, eCmdHdlrInt, NULL,
                                 offsetof(rsconf_t, globals.mainQ.iMainMsgQtoWrkShutdown), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"mainmsgqueuedequeueslowdown", 0, eCmdHdlrInt, NULL,
                                 offsetof(rsconf_t, globals.mainQ.iMainMsgQDeqSlowdown), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"mainmsgqueueworkerthreadminimummessages", 0, eCmdHdlrInt, NULL,
                                 offsetof(rsconf_t, globals.mainQ.iMainMsgQWrkMinMsgs), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"mainmsgqueuemaxfilesize", 0, eCmdHdlrSize, NULL,
                                 offsetof(rsconf_t, globals.mainQ.iMainMsgQueMaxFileSize), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"mainmsgqueuedequeuebatchsize", 0, eCmdHdlrSize, NULL,
                                 offsetof(rsconf_t, globals.mainQ.iMainMsgQueDeqBatchSize), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"mainmsgqueuemaxdiskspace", 0, eCmdHdlrSize, NULL,
                                 offsetof(rsconf_t, globals.mainQ.iMainMsgQueMaxDiskSpace), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"mainmsgqueuesaveonshutdown", 0, eCmdHdlrBinary, NULL,
                                 offsetof(rsconf_t, globals.mainQ.bMainMsgQSaveOnShutdown), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"mainmsgqueuedequeuetimebegin", 0, eCmdHdlrInt, NULL,
                                 offsetof(rsconf_t, globals.mainQ.iMainMsgQueueDeqtWinFromHr), NULL));
    CHKiRet(regCfSysLineHdlrConf((uchar *)"mainmsgqueuedequeuetimeend", 0, eCmdHdlrInt, NULL,
                                 offsetof(rsconf_t, globals.mainQ.iMainMsgQueueDeqtWinToHr), NULL));
    /* moddir is a bit hard problem -- because it actually needs to
     * modify a setting that is specific to module.c. The important point
     * is that this action MUST actually be carried out during config load,
     * because we must load modules in order to get their config extensions
     * (no way around).
     * TODO: think about a clean solution
     */
    CHKiRet(regCfSysLineHdlr((uchar *)"moddir", 0, eCmdHdlrGetWord, setModDir, NULL, NULL));

    /* finally, the reset handler */
    CHKiRet(
        regCfSysLineHdlr((uchar *)"resetconfigvariables", 1, eCmdHdlrCustomHandler, resetConfigVariables, NULL, NULL));
    bRegistered = 1;

finalize_it:
    RETiRet;
}


/* Per-load part of the legacy config system init: everything that belongs
 * to the config being loaded (loadConf), done for every load.
 */
static rsRetVal initLegacyConf(void) {
    DEFiRet;
    uchar *pTmp;
    ruleset_t *pRuleset;

    DBGPRINTF("doing legacy config system init\n");
    /* construct the default ruleset */
    ruleset.Construct(&pRuleset);
    ruleset.SetName(pRuleset, UCHAR_CONSTANT("RSYSLOG_DefaultRuleset"));
    ruleset.ConstructFinalize(loadConf, pRuleset);
    rulesetSetCurrRulesetPtr(pRuleset);

    CHKiRet(regLegacyConfHdlrs());

    /* initialize the build-in templates */
    pTmp = template_DebugFormat;
    tplAddLine(loadConf, "RSYSLOG_DebugFormat", &pTmp);
    pTmp = template_SyslogProtocol23Format;
    tplAddLine(loadConf, "RSYSLOG_SyslogProtocol23Format", &pTmp);
    pTmp = template_SyslogRFC5424Format;
    tplAddLine(loadConf, "RSYSLOG_SyslogRFC5424Format", &pTmp);
    pTmp = template_FileFormat; /* new format for files with high-precision stamp */
    tplAddLine(loadConf, "RSYSLOG_FileFormat", &pTmp);
    pTmp = template_TraditionalFileFormat;
    tplAddLine(loadConf, "RSYSLOG_TraditionalFileFormat", &pTmp);
    pTmp = template_WallFmt;
    tplAddLine(loadConf, " WallFmt", &pTmp);
    pTmp = template_ForwardFormat;
    tplAddLine(loadConf, "RSYSLOG_ForwardFormat", &pTmp);
    pTmp = template_TraditionalForwardFormat;
    tplAddLine(loadConf, "RSYSLOG_TraditionalForwardFormat", &pTmp);
    pTmp = template_StdUsrMsgFmt;
    tplAddLine(loadConf, " StdUsrMsgFmt", &pTmp);
    pTmp = template_StdDBFmt;
    tplAddLine(loadConf, " StdDBFmt", &pTmp);
    pTmp = template_SysklogdFileFormat;
    tplAddLine(loadConf, "RSYSLOG_SysklogdFileFormat", &pTmp);
    pTmp = template_StdPgSQLFmt;
    tplAddLine(loadConf, " StdPgSQLFmt", &pTmp);
    pTmp = template_StdJSONFmt;
    tplAddLine(loadConf, " StdJSONFmt", &pTmp);
    pTmp = template_FullJSONFmt;
    tplAddLine(loadConf, " FullJSONFmt", &pTmp);
    pTmp = template_StdClickHouseFmt;
    tplAddLine(loadConf, " StdClickHouseFmt", &pTmp);
    pTmp = template_StdOmSenderTrack_senderid;
    tplAddLine(loadConf, " StdOmSenderTrack-senderid", &pTmp);
    pTmp = template_PerSourceKey;
    tplAddLine(loadConf, "RSYSLOG_PerSourceKey", &pTmp);
    pTmp = template_spoofadr;
    tplLastStaticInit(loadConf, tplAddLine(loadConf, "RSYSLOG_omudpspoofDfltSourceTpl", &pTmp));

finalize_it:
    RETiRet;
}


/* validate the configuration pointed by conf, generate error messages, do
 * optimizations, etc, etc,...
 */
static rsRetVal validateConf(rsconf_t *cnf) {
    DEFiRet;

    /* some checks */
    if (cnf->globals.mainQ.iMainMsgQueueNumWorkers < 1) {
        LogError(0, NO_ERRCODE, "$MainMsgQueueNumWorkers must be at least 1! Set to 1.\n");
        cnf->globals.mainQ.iMainMsgQueueNumWorkers = 1;
    }

    if (cnf->globals.mainQ.MainMsgQueType == QUEUETYPE_SEGMENTED_DISK) {
        if (glbl.GetWorkDir(cnf) == NULL) {
            LogError(0, RS_RET_CONF_PARAM_INVLD,
                     "No $WorkDirectory specified - can not run main "
                     "message queue in segmentedDisk mode.\n");
            return RS_RET_CONF_PARAM_INVLD;
        }
        if (cnf->globals.mainQ.pszMainMsgQFName == NULL) {
            LogError(0, RS_RET_CONF_PARAM_INVLD,
                     "No $MainMsgQueueFileName specified - can not run main "
                     "message queue in segmentedDisk mode.\n");
            return RS_RET_CONF_PARAM_INVLD;
        }
    } else if (cnf->globals.mainQ.MainMsgQueType == QUEUETYPE_DISK) {
        errno = 0; /* for logerror! */
        if (glbl.GetWorkDir(cnf) == NULL) {
            LogError(0, NO_ERRCODE,
                     "No $WorkDirectory specified - can not run main "
                     "message queue in disk-backed mode. Using 'FixedArray' instead.\n");
            cnf->globals.mainQ.MainMsgQueType = QUEUETYPE_FIXED_ARRAY;
        }
        if (cnf->globals.mainQ.pszMainMsgQFName == NULL) {
            LogError(0, NO_ERRCODE,
                     "No $MainMsgQueueFileName specified - can not run main "
                     "message queue in disk-backed mode. Using 'FixedArray' instead.\n");
            cnf->globals.mainQ.MainMsgQueType = QUEUETYPE_FIXED_ARRAY;
        }
    }
    RETiRet;
}


/* Print a one-line summary of a loaded config to stderr. This is a
 * developer aid for the repeatable-load work (config reload): two loads of
 * the same config must produce the same summary.
 */
/* print the action settings that legacy $Action... directives can set */
static rsRetVal devPrintAction(void *const pData, void *const pParam) {
    const action_t *const pAction = (const action_t *)pData;
    fprintf(stderr,
            "rsyslogd: dev: %s: action %d: module=%s resumeInterval=%d resumeRetryCount=%d execWhenPrevSusp=%d "
            "execOnceInterval=%d execEveryNth=%d writeAllMarkMsgs=%d repMsgHasMsg=%d\n",
            (const char *)pParam, pAction->iActionNbr, (const char *)module.GetName(pAction->pMod),
            pAction->iResumeInterval, pAction->iResumeRetryCount, (int)pAction->bExecWhenPrevSusp,
            pAction->iSecsExecOnceInterval, pAction->iExecEveryNthOccur, (int)pAction->bWriteAllMarkMsgs,
            (int)pAction->bRepMsgHasMsg);
    return RS_RET_OK;
}

void rsconfDevPrintSummary(rsconf_t *const cnf, const char *const label) {
    int nRulesets = 0;
    int nTemplates = 0;
    int nModules = 0;
    int nParsers = 0;

    if (cnf == NULL) {
        fprintf(stderr, "rsyslogd: dev: %s: no config\n", label);
        return;
    }
    llGetNumElts(&cnf->rulesets.llRulesets, &nRulesets);
    for (struct template *t = cnf->templates.root; t != NULL; t = t->pNext) ++nTemplates;
    for (cfgmodules_etry_t *m = cnf->modules.root; m != NULL; m = m->next) ++nModules;
    for (parserList_t *p = cnf->parsers.pParsLstRoot; p != NULL; p = p->pNext) ++nParsers;
    fprintf(stderr, "rsyslogd: dev: %s: rulesets=%d actions=%d templates=%d modules=%d parsers=%d\n", label, nRulesets,
            cnf->actions.iActionNbr, nTemplates, nModules, nParsers);
    ruleset.IterateAllActions(cnf, devPrintAction, (void *)label);
}


/* Load a configuration. This will do all necessary steps to create
 * the in-memory representation of the configuration, including support
 * for multiple configuration languages.
 * Note that to support the legacy language we must provide some global
 * object that holds the currently-being-loaded config ptr.
 * Begun 2011-04-20, rgerhards
 */
static rsRetVal load(rsconf_t **cnf, uchar *confFile) {
    int iNbrActions = 0;
    int r;
    rsRetVal delayed_iRet = RS_RET_OK;
    DEFiRet;

    CHKiRet(rsconfConstruct(&loadConf));
    loadConf->bDetached = detachedLoadActive;
    /* ourConf is the running config. At startup there is none yet, and code
     * that runs during the load and needs "the current config" (e.g. error
     * message settings) has always used the config being loaded. Keep that
     * for the first load. A later load (config reload) leaves ourConf alone,
     * so the running daemon keeps using its running config.
     */
    if (ourConf == NULL) ourConf = loadConf;

    glblPrepCnf(); /* drop per-load global() state a previous load left */
    actionResetLegacyCnf(); /* legacy $Action... defaults start fresh */
    /* The lexer's line counter is only reset when it opens a RainerScript
     * file; the YAML loader reports positions through it as well. Start every
     * load the way the first one starts. */
    yylineno = 1;
    CHKiRet(loadBuildInModules());
    CHKiRet(initLegacyConf());

    /* open the configuration file; route .yaml/.yml to the YAML loader */
    {
        const char *ext = strrchr((const char *)confFile, '.');
        int is_yaml = (ext != NULL && (!strcmp(ext, ".yaml") || !strcmp(ext, ".yml")));
#ifdef HAVE_LIBYAML
        if (is_yaml) {
            rsRetVal yr = yamlconf_load((const char *)confFile);
            if (yr == RS_RET_OK) {
                r = 0;
            } else if (yr == RS_RET_CONF_FILE_NOT_FOUND) {
                r = 2;
            } else {
                r = 1;
            }
            /* Flush any inline RainerScript script: blocks that were queued
             * into the flex buffer stack by cnfAddConfigBuffer(). */
            if (r == 0 && cnfHasPendingBuffers()) {
                r = yyparse();
            }
        } else {
#endif
            r = cnfSetLexFile((char *)confFile);
            if (r == 0) r = yyparse();
#ifdef HAVE_LIBYAML
        }
#else
        if (is_yaml) {
            LogError(0, RS_RET_ERR,
                     "YAML config file '%s' requested but rsyslog was built "
                     "without libyaml support (install libyaml-dev and "
                     "recompile)",
                     confFile);
            r = 1;
        }
#endif
        if (r == 0) conf.GetNbrActActions(loadConf, &iNbrActions);
    }

    /* The config asked to abort the load (the reason is already on stderr).
     * Stop here, before the optimizer and checks add unrelated messages. */
    if (loadConf->load_abort_requested) {
        tellLexEndParsing();
        ABORT_FINALIZE(RS_RET_CONF_LOAD_ABORTED);
    }

    /* we run the optimizer even if we have an error, as it may spit out
     * additional error messages and we want to see these even if we abort.
     */
    rulesetOptimizeAll(loadConf);

    if (r == 1) {
        LogError(0, RS_RET_CONF_PARSE_ERROR,
                 "could not interpret master "
                 "config file '%s'.",
                 confFile);
        /* we usually keep running with the failure, so we need to continue for now */
        delayed_iRet = RS_RET_CONF_PARSE_ERROR;
    } else if (r == 2) { /* file not found? */
        LogError(errno, RS_RET_CONF_FILE_NOT_FOUND, "could not open config file '%s'", confFile);
        ABORT_FINALIZE(RS_RET_CONF_FILE_NOT_FOUND);
    } else if ((iNbrActions == 0) && !(iConfigVerify & CONF_VERIFY_PARTIAL_CONF)) {
        LogError(0, RS_RET_NO_ACTIONS,
                 "there are no active actions configured. "
                 "Inputs would run, but no output whatsoever were created.");
        ABORT_FINALIZE(RS_RET_NO_ACTIONS);
    }
    tellLexEndParsing();
    DBGPRINTF("Number of actions in this configuration: %d\n", loadConf->actions.iActionNbr);

    CHKiRet(tellCoreConfigLoadDone());
    tellModulesConfigLoadDone();

    CHKiRet(tellModulesCheckConfig());
    CHKiRet(checkParserInstances());
    CHKiRet(validateConf(loadConf));
    CHKiRet(loadMainQueue());
    CHKiRet(rulesetValidateLocalQueues(loadConf));

    /* A detached config is always compared with the running one; a config
     * that is run keeps its description only if the reload report needs it.
     */
    reloadDescFinishLoad(loadConf, loadConf->bDetached || loadConf->globals.reloadOnHUP != 0 ||
                                       (iConfigVerify && getenv("RSYSLOG_DEV_DESCRIBE") != NULL));

    if (iConfigVerify && !rsconfTranslateEnabled()) {
        if (iRet == RS_RET_OK) iRet = RS_RET_VALIDATION_RUN;
        FINALIZE;
    }

    /* all OK, pass loaded conf to caller. Threads of modules that were started
     * during the load may already log and read it, see errmsg.c. */
    PREFER_STORE_PTR(cnf, loadConf);
    /* Keep loadConf valid until activation. If the config system is ever
     * extended beyond a single in-flight load and explicit config context is
     * threaded through all load-time helpers, reconsider clearing it here.
     */

    dbgprintf("rsyslog finished loading master config %p\n", loadConf);
    rsconfDebugPrint(loadConf);

finalize_it:
    if (iRet != RS_RET_CONF_LOAD_ABORTED && loadConf != NULL &&
        (loadConf->local_config_requested || loadConf->local_config_error) &&
        (loadConf->local_config_error || hadErrMsgs() || (iRet != RS_RET_OK && iRet != RS_RET_VALIDATION_RUN) ||
         delayed_iRet != RS_RET_OK)) {
        loadConf->local_config_error = 1;
        iRet = RS_RET_LOCAL_QUEUE_CONFIG;
    }
    if (iRet == RS_RET_OK && delayed_iRet != RS_RET_OK) {
        iRet = delayed_iRet;
    }
    RETiRet;
}


/* Load a config without touching the running daemon (config reload).
 * The config is never activated by this call. On return, loadConf points to
 * the new config, also on error; the caller must reset loadConf and dispose
 * of the config with rsconfDiscard().
 */
rsRetVal rsconfLoadDetached(rsconf_t **ppThis, uchar *confFile) {
    DEFiRet;
    assert(!detachedLoadActive);
    detachedLoadActive = 1;
    iRet = load(ppThis, confFile);
    detachedLoadActive = 0;
    RETiRet;
}


/* Free a config that was loaded but never activated, including its actions,
 * rulesets and main queue. No worker of it may be running (none is started
 * before activation).
 */
rsRetVal rsconfDiscard(rsconf_t **ppThis) {
    rsconf_t *const cnf = *ppThis;
    DEFiRet;

    if (cnf == NULL) FINALIZE;
    ruleset.DestructAllActions(cnf);
    if (cnf->pMsgQueue != NULL) {
        qqueueDestruct(&cnf->pMsgQueue);
        cnf->pMsgQueue = NULL;
    }
    iRet = rsconfDestruct(ppThis);
finalize_it:
    RETiRet;
}


/* queryInterface function
 */
BEGINobjQueryInterface(rsconf)
    CODESTARTobjQueryInterface(rsconf);
    if (pIf->ifVersion != rsconfCURR_IF_VERSION) { /* check for current version, increment on each change */
        ABORT_FINALIZE(RS_RET_INTERFACE_NOT_SUPPORTED);
    }

    /* ok, we have the right interface, so let's fill it
     * Please note that we may also do some backwards-compatibility
     * work here (if we can support an older interface version - that,
     * of course, also affects the "if" above).
     */
    pIf->Destruct = rsconfDestruct;
    pIf->DebugPrint = rsconfDebugPrint;
    pIf->Load = load;
    pIf->Activate = activate;
finalize_it:
ENDobjQueryInterface(rsconf)


/* Initialize the rsconf class. Must be called as the very first method
 * before anything else is called inside this class.
 */
BEGINObjClassInit(rsconf, 1, OBJ_IS_CORE_MODULE) /* class, version */
    /* request objects we use */
    CHKiRet(objUse(ruleset, CORE_COMPONENT));
    CHKiRet(objUse(module, CORE_COMPONENT));
    CHKiRet(objUse(conf, CORE_COMPONENT));
    CHKiRet(objUse(glbl, CORE_COMPONENT));
    CHKiRet(objUse(datetime, CORE_COMPONENT));
    CHKiRet(objUse(parser, CORE_COMPONENT));

    /* now set our own handlers */
    OBJSetMethodHandler(objMethod_DEBUGPRINT, rsconfDebugPrint);
    OBJSetMethodHandler(objMethod_CONSTRUCTION_FINALIZER, rsconfConstructFinalize);
ENDObjClassInit(rsconf)


/* De-initialize the rsconf class.
 */
BEGINObjClassExit(rsconf, OBJ_IS_CORE_MODULE) /* class, version */
    objRelease(ruleset, CORE_COMPONENT);
    objRelease(module, CORE_COMPONENT);
    objRelease(conf, CORE_COMPONENT);
    objRelease(glbl, CORE_COMPONENT);
    objRelease(datetime, CORE_COMPONENT);
    objRelease(parser, CORE_COMPONENT);
ENDObjClassExit(rsconf)
