/* SPDX-License-Identifier: Apache-2.0 */

/* ommysql.c
 * This is the implementation of the build-in output module for MySQL.
 *
 * NOTE: read comments in module-template.h to understand how this file
 *       works!
 *
 * File begun on 2007-07-20 by RGerhards (extracted from syslogd.c)
 *
 * Copyright 2007-2026 Adiscon GmbH.
 *
 * This file is part of rsyslog.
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
#include <stdbool.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <signal.h>
#include <errno.h>
#include <time.h>
#include <netdb.h>
#include <mysql.h>
#include <mysqld_error.h>
#include "conf.h"
#include "syslogd-types.h"
#include "srUtils.h"
#include "template.h"
#include "module-template.h"
#include "errmsg.h"
#include "cfsysline.h"
#include "parserif.h"

/* MySQL 8.0.24 introduced this server error. Older client headers may not
 * define it even when the client can receive it from a newer MySQL server.
 */
#ifndef ER_CLIENT_INTERACTION_TIMEOUT
    #define ER_CLIENT_INTERACTION_TIMEOUT 4031
#endif

MODULE_TYPE_OUTPUT;
MODULE_TYPE_NOKEEP;
MODULE_CNFNAME("ommysql")

static rsRetVal resetConfigVariables(uchar __attribute__((unused)) * pp, void __attribute__((unused)) * pVal);


/* internal structures
 */
DEF_OMOD_STATIC_DATA;

/* mysql_real_connect() reads the client option files, and libmysqlclient keeps
 * the result in process-wide containers without any locking. Concurrent calls
 * can corrupt the heap, so all connects of this module are serialized, across
 * workers and actions. Established connections do not need this.
 * This is a flag with a condition variable, not a mutex held during the
 * connect: queues are shut down one after the other, so a worker that waits for
 * another action's connect must be cancellable, and pthread_mutex_lock() is not.
 */
static pthread_mutex_t mut_connect = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cond_connect = PTHREAD_COND_INITIALIZER;
static int connect_active = 0; /* guarded by mut_connect */

typedef struct _instanceData {
    char dbsrv[MAXHOSTNAMELEN + 1]; /* IP or hostname of DB server*/
    unsigned int dbsrvPort; /* port of MySQL server */
    char dbname[_DB_MAXDBLEN + 1]; /* DB name */
    char dbuid[_DB_MAXUNAMELEN + 1]; /* DB user */
    char dbpwd[_DB_MAXPWDLEN + 1]; /* DB user's password */
    uchar *configfile; /* MySQL Client Configuration File */
    uchar *configsection; /* MySQL Client Configuration Section */
    uchar *tplName; /* format template to use */
    uchar *socket; /* MySQL socket path */
} instanceData;

typedef struct wrkrInstanceData {
    instanceData *pData;
    MYSQL *hmysql; /* handle to MySQL */
    unsigned uLastMySQLErrno; /* last errno returned by MySQL or 0 if all is well */
    bool threadInitialized; /* whether mysql_thread_init() succeeded */
    char *sqlBuf; /* per-worker reusable SQL buffer */
    size_t sqlBufCap; /* capacity of sqlBuf */
} wrkrInstanceData_t;

typedef struct configSettings_s {
    int iSrvPort; /* database server port */
    uchar *pszMySQLConfigFile; /* MySQL Client Configuration File */
    uchar *pszMySQLConfigSection; /* MySQL Client Configuration Section */
} configSettings_t;
static configSettings_t cs;

/* tables for interfacing with the v6 config system */
/* action (instance) parameters */
static struct cnfparamdescr actpdescr[] = {
    {"server", eCmdHdlrGetWord, 1},
    {"db", eCmdHdlrGetWord, 1},
    {"uid", eCmdHdlrGetWord, 1},
    {"pwd", eCmdHdlrGetWord, 1},
    {"serverport", eCmdHdlrInt, 0},
    {"mysqlconfig.file", eCmdHdlrGetWord, 0},
    {"mysqlconfig.section", eCmdHdlrGetWord, 0},
    {"template", eCmdHdlrGetWord, 0},
    {"socket", eCmdHdlrGetWord, 0},
};
static struct cnfparamblk actpblk = {CNFPARAMBLK_VERSION, sizeof(actpdescr) / sizeof(struct cnfparamdescr), actpdescr};


BEGINinitConfVars /* (re)set config variables to default values */
    CODESTARTinitConfVars;
    resetConfigVariables(NULL, NULL);
ENDinitConfVars


BEGINcreateInstance
    CODESTARTcreateInstance;
ENDcreateInstance


BEGINcreateWrkrInstance
    CODESTARTcreateWrkrInstance;
    pWrkrData->hmysql = NULL;
    pWrkrData->threadInitialized = false;
    pWrkrData->sqlBuf = NULL;
    pWrkrData->sqlBufCap = 0;
ENDcreateWrkrInstance


BEGINisCompatibleWithFeature
    CODESTARTisCompatibleWithFeature;
    if (eFeat == sFEATURERepeatedMsgReduction) iRet = RS_RET_OK;
ENDisCompatibleWithFeature


static void closeMySQL(wrkrInstanceData_t *pWrkrData) {
    if (pWrkrData->hmysql != NULL) {
        mysql_close(pWrkrData->hmysql);
        pWrkrData->hmysql = NULL;
    }
}

BEGINfreeInstance
    CODESTARTfreeInstance;
    free(pData->configfile);
    free(pData->configsection);
    free(pData->tplName);
    free(pData->socket);
ENDfreeInstance


BEGINfreeWrkrInstance
    CODESTARTfreeWrkrInstance;
    closeMySQL(pWrkrData);
    if (pWrkrData->threadInitialized) {
        mysql_thread_end();
        pWrkrData->threadInitialized = false;
    }
    free(pWrkrData->sqlBuf);
ENDfreeWrkrInstance


BEGINdbgPrintInstInfo
    CODESTARTdbgPrintInstInfo;
    /* nothing special here */
ENDdbgPrintInstInfo


/* log a database error with descriptive message.
 * We check if we have a valid MySQL handle. If not, we simply
 * report an error, but can not be specific. RGerhards, 2007-01-30
 */
static void reportDBError(wrkrInstanceData_t *pWrkrData, int bSilent) {
    char errMsg[512];
    unsigned uMySQLErrno;

    /* output log message */
    errno = 0;
    if (pWrkrData->hmysql == NULL) {
        LogError(0, NO_ERRCODE, "ommysql: unknown DB error occurred - could not obtain MySQL handle");
    } else { /* we can ask mysql for the error description... */
        uMySQLErrno = mysql_errno(pWrkrData->hmysql);
        snprintf(errMsg, sizeof(errMsg), "db error (%u): %s\n", uMySQLErrno, mysql_error(pWrkrData->hmysql));
        if (bSilent || uMySQLErrno == pWrkrData->uLastMySQLErrno)
            dbgprintf("mysql, DBError(silent): %s\n", errMsg);
        else {
            pWrkrData->uLastMySQLErrno = uMySQLErrno;
            LogError(0, NO_ERRCODE, "ommysql: %s", errMsg);
        }
    }

    return;
}


/* also the cancellation cleanup handler for a worker inside the connect */
static void end_connect(void __attribute__((unused)) * arg) {
    pthread_mutex_lock(&mut_connect);
    connect_active = 0;
    pthread_cond_signal(&cond_connect);
    pthread_mutex_unlock(&mut_connect);
}


/* Call mysql_real_connect() while no other worker is inside it. The worker can
 * be cancelled both while it waits for its turn and during the connect.
 */
static MYSQL *connect_serialized(wrkrInstanceData_t *pWrkrData) {
    const instanceData *const pData = pWrkrData->pData;
    MYSQL *result;

    pthread_mutex_lock(&mut_connect);
    pthread_cleanup_push(mutexCancelCleanup, &mut_connect);
    while (connect_active) {
        pthread_cond_wait(&cond_connect, &mut_connect);
    }
    connect_active = 1;
    pthread_cleanup_pop(1);

    pthread_cleanup_push(end_connect, NULL);
    result = mysql_real_connect(pWrkrData->hmysql, pData->dbsrv, pData->dbuid, pData->dbpwd, pData->dbname,
                                pData->dbsrvPort, (const char *)pData->socket, 0);
    pthread_cleanup_pop(1);
    return result;
}


/* The following function is responsible for initializing a
 * MySQL connection.
 * Initially added 2004-10-28 mmeckelein
 */
static rsRetVal initMySQL(wrkrInstanceData_t *pWrkrData, int bSilent) {
    instanceData *pData;
    DEFiRet;

    assert(pWrkrData->hmysql == NULL);
    pData = pWrkrData->pData;

    if (!pWrkrData->threadInitialized) {
        if (mysql_thread_init()) {
            LogError(0, RS_RET_SUSPENDED, "ommysql: failed to initialize thread for MySQL client library");
            ABORT_FINALIZE(RS_RET_SUSPENDED);
        }
        pWrkrData->threadInitialized = true;
    }

    pWrkrData->hmysql = mysql_init(NULL);
    if (pWrkrData->hmysql == NULL) {
        LogError(0, RS_RET_SUSPENDED, "can not initialize MySQL handle");
        iRet = RS_RET_SUSPENDED;
    } else { /* we could get the handle, now on with work... */
        mysql_options(pWrkrData->hmysql, MYSQL_READ_DEFAULT_GROUP,
                      ((pData->configsection != NULL) ? (char *)pData->configsection : "client"));
        if (pData->configfile != NULL) {
            FILE *fp;
            fp = fopen((char *)pData->configfile, "r");
            int err = errno;
            if (fp == NULL) {
                char msg[512];
                snprintf(msg, sizeof(msg), "Could not open '%s' for reading", pData->configfile);
                if (bSilent) {
                    char errStr[512];
                    rs_strerror_r(err, errStr, sizeof(errStr));
                    dbgprintf("mysql configuration error(%d): %s - %s\n", err, msg, errStr);
                } else
                    LogError(err, NO_ERRCODE, "mysql configuration error: %s\n", msg);
            } else {
                fclose(fp);
                mysql_options(pWrkrData->hmysql, MYSQL_READ_DEFAULT_FILE, pData->configfile);
            }
        }
        /* Connect to database */
        if (connect_serialized(pWrkrData) == NULL) {
            reportDBError(pWrkrData, bSilent);
            closeMySQL(pWrkrData); /* ignore any error we may get */
            ABORT_FINALIZE(RS_RET_SUSPENDED);
        }
        if (mysql_autocommit(pWrkrData->hmysql, 0)) {
            LogMsg(0, NO_ERRCODE, LOG_WARNING,
                   "ommysql: activating autocommit failed, "
                   "some data may be duplicated\n");
            reportDBError(pWrkrData, 0);
        }
    }

finalize_it:
    RETiRet;
}


/* The following function writes the current log entry
 * to an established MySQL session.
 * Initially added 2004-10-28 mmeckelein
 */
static rsRetVal writeMySQL(wrkrInstanceData_t *pWrkrData, const uchar *const psz, const bool isTransactionStart) {
    DEFiRet;

    /* see if we are ready to proceed */
    if (pWrkrData->hmysql == NULL) {
        CHKiRet(initMySQL(pWrkrData, 0));
    }

    /* ensure per-worker buffer exists and is large enough */
    const size_t need = strlen((const char *)psz) + 1;
    if (need > pWrkrData->sqlBufCap) {
        size_t newCap = pWrkrData->sqlBufCap == 0 ? need : pWrkrData->sqlBufCap;
        while (newCap < need) {
            if (newCap > SIZE_MAX / 2) {
                newCap = need; /* avoid overflow */
                break;
            }
            newCap *= 2;
        }
        char *newBuf = realloc(pWrkrData->sqlBuf, newCap);
        if (newBuf == NULL) {
            ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
        }
        pWrkrData->sqlBuf = newBuf;
        pWrkrData->sqlBufCap = newCap;
    }
    /* TSAN note: see plugins/ommysql/README.md about libmysqlclient races. */
    memcpy(pWrkrData->sqlBuf, psz, need);

    /* try insert */
    if (mysql_query(pWrkrData->hmysql, pWrkrData->sqlBuf)) {
        const int mysql_err = mysql_errno(pWrkrData->hmysql);
        const char *serverInfo = mysql_get_server_info(pWrkrData->hmysql);
        const bool isMySQLWaitTimeout = isTransactionStart && mysql_err == ER_CLIENT_INTERACTION_TIMEOUT &&
                                        mysql_get_server_version(pWrkrData->hmysql) >= 80024 && serverInfo != NULL &&
                                        strstr(serverInfo, "MariaDB") == NULL;
        /* We assume server error codes are non-recoverable, mainly data errors.
         * This also means we need to differentiate between client and server error
         * codes. Unfortunately, the API does not provide a specified function for
         * this. Howerver, error codes 2000..2999 are currently client error codes.
         * So we use this as guideline. MySQL 8.0.24+ also reports a wait_timeout
         * disconnect as server error 4031. Retry it only for START TRANSACTION:
         * reconnecting after an earlier statement in the transaction could lose
         * that statement when the connection is closed. MariaDB uses 4031 for a
         * different, permanent SQL error, so exclude MariaDB servers.
         */
        if ((mysql_err < 2000 || mysql_err > 2999) && !isMySQLWaitTimeout) {
            reportDBError(pWrkrData, 0);
            LogError(0, RS_RET_DATAFAIL, "The error statement was: %s", psz);
            ABORT_FINALIZE(RS_RET_DATAFAIL);
        }
        /* potentially recoverable error occurred, try to re-init connection and retry */
        closeMySQL(pWrkrData); /* close the current handle */
        CHKiRet(initMySQL(pWrkrData, 0)); /* try to re-open */
        /* retry with the same per-worker buffer contents */
        if (mysql_query(pWrkrData->hmysql, pWrkrData->sqlBuf)) { /* re-try insert */
            /* we failed, giving up for now */
            DBGPRINTF("ommysql: suspending due to failed write of '%s'\n", psz);
            reportDBError(pWrkrData, 0);
            closeMySQL(pWrkrData); /* free ressources */
            ABORT_FINALIZE(RS_RET_SUSPENDED);
        }
    }

finalize_it:
    if (iRet == RS_RET_OK) {
        pWrkrData->uLastMySQLErrno = 0; /* reset error for error supression */
    }

    RETiRet;
}


BEGINtryResume
    CODESTARTtryResume;
    if (pWrkrData->hmysql == NULL) {
        iRet = initMySQL(pWrkrData, 1);
    }
ENDtryResume

BEGINbeginTransaction
    CODESTARTbeginTransaction;
    /* no-op: serialization is handled inside commitTransaction */
ENDbeginTransaction

/* no extra wrapper needed; locking is at transaction scope */
BEGINcommitTransaction
    CODESTARTcommitTransaction;
    DBGPRINTF("ommysql: commitTransaction\n");
    CHKiRet(writeMySQL(pWrkrData, (uchar *)"START TRANSACTION", true));

    for (unsigned i = 0; i < nParams; ++i) {
        iRet = writeMySQL(pWrkrData, actParam(pParams, 1, i, 0).param, false);
        if (iRet != RS_RET_OK && iRet != RS_RET_DEFER_COMMIT && iRet != RS_RET_PREVIOUS_COMMITTED) {
            if (pWrkrData->hmysql == NULL) {
                DBGPRINTF(
                    "ommysql: server error: hmysql is closed, transaction rollback "
                    "will not be tried (it probably already happened)\n");
            } else if (mysql_rollback(pWrkrData->hmysql) != 0) {
                DBGPRINTF("ommysql: server error: transaction could not be rolled back\n");
            }
            ABORT_FINALIZE(iRet);
        }
    }

    if (pWrkrData->hmysql == NULL) {
        DBGPRINTF("ommysql: transaction connection closed before commit\n");
        ABORT_FINALIZE(RS_RET_SUSPENDED);
    }
    if (mysql_commit(pWrkrData->hmysql) != 0) {
        DBGPRINTF("ommysql: server error: transaction not committed\n");
        reportDBError(pWrkrData, 0);
        ABORT_FINALIZE(RS_RET_SUSPENDED);
    }
    DBGPRINTF("ommysql: transaction committed\n");
finalize_it:
    if (iRet != RS_RET_OK && iRet != RS_RET_PREVIOUS_COMMITTED && iRet != RS_RET_DEFER_COMMIT &&
        pWrkrData->hmysql != NULL) {
        closeMySQL(pWrkrData);
    }
ENDcommitTransaction

static inline void setInstParamDefaults(instanceData *pData) {
    pData->dbsrvPort = 0;
    pData->configfile = NULL;
    pData->configsection = NULL;
    pData->tplName = NULL;
    pData->socket = NULL;
}


/* note: we use the fixed-size buffers inside the config object to avoid
 * changing too much of the previous plumbing. rgerhards, 2012-02-02
 */
BEGINnewActInst
    struct cnfparamvals *pvals;
    int i;
    char *cstr;
    size_t len;
    CODESTARTnewActInst;
    if ((pvals = nvlstGetParams(lst, &actpblk, NULL)) == NULL) {
        ABORT_FINALIZE(RS_RET_MISSING_CNFPARAMS);
    }

    CHKiRet(createInstance(&pData));
    setInstParamDefaults(pData);

    CODE_STD_STRING_REQUESTparseSelectorAct(1) for (i = 0; i < actpblk.nParams; ++i) {
        if (!pvals[i].bUsed) continue;
        if (!strcmp(actpblk.descr[i].name, "server")) {
            cstr = es_str2cstr(pvals[i].val.d.estr, NULL);
            len = es_strlen(pvals[i].val.d.estr);
            if (len >= sizeof(pData->dbsrv) - 1) {
                parser_errmsg(
                    "ommysql: dbname parameter longer than supported "
                    "maximum of %d characters",
                    (int)sizeof(pData->dbsrv) - 1);
                ABORT_FINALIZE(RS_RET_PARAM_ERROR);
            }
            memcpy(pData->dbsrv, cstr, len + 1);
            free(cstr);
        } else if (!strcmp(actpblk.descr[i].name, "serverport")) {
            pData->dbsrvPort = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "db")) {
            cstr = es_str2cstr(pvals[i].val.d.estr, NULL);
            len = es_strlen(pvals[i].val.d.estr);
            if (len >= sizeof(pData->dbname) - 1) {
                parser_errmsg(
                    "ommysql: dbname parameter longer than supported "
                    "maximum of %d characters",
                    (int)sizeof(pData->dbname) - 1);
                ABORT_FINALIZE(RS_RET_PARAM_ERROR);
            }
            memcpy(pData->dbname, cstr, len + 1);
            free(cstr);
        } else if (!strcmp(actpblk.descr[i].name, "uid")) {
            cstr = es_str2cstr(pvals[i].val.d.estr, NULL);
            len = es_strlen(pvals[i].val.d.estr);
            if (len >= sizeof(pData->dbuid) - 1) {
                parser_errmsg(
                    "ommysql: uid parameter longer than supported "
                    "maximum of %d characters",
                    (int)sizeof(pData->dbuid) - 1);
                ABORT_FINALIZE(RS_RET_PARAM_ERROR);
            }
            memcpy(pData->dbuid, cstr, len + 1);
            free(cstr);
        } else if (!strcmp(actpblk.descr[i].name, "pwd")) {
            cstr = es_str2cstr(pvals[i].val.d.estr, NULL);
            len = es_strlen(pvals[i].val.d.estr);
            if (len >= sizeof(pData->dbpwd) - 1) {
                parser_errmsg(
                    "ommysql: pwd parameter longer than supported "
                    "maximum of %d characters",
                    (int)sizeof(pData->dbpwd) - 1);
                ABORT_FINALIZE(RS_RET_PARAM_ERROR);
            }
            memcpy(pData->dbpwd, cstr, len + 1);
            free(cstr);
        } else if (!strcmp(actpblk.descr[i].name, "mysqlconfig.file")) {
            CHKmalloc(pData->configfile = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "mysqlconfig.section")) {
            CHKmalloc(pData->configsection = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "template")) {
            CHKmalloc(pData->tplName = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "socket")) {
            CHKmalloc(pData->socket = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else {
            dbgprintf(
                "ommysql: program error, non-handled "
                "param '%s'\n",
                actpblk.descr[i].name);
        }
    }

    if (pData->tplName == NULL) {
        CHKiRet(OMSRsetEntry(*ppOMSR, 0, (uchar *)strdup(" StdDBFmt"), OMSR_RQD_TPL_OPT_SQL));
    } else {
        CHKiRet(OMSRsetEntry(*ppOMSR, 0, (uchar *)strdup((char *)pData->tplName), OMSR_RQD_TPL_OPT_SQL));
    }
    CODE_STD_FINALIZERnewActInst;
    cnfparamvalsDestruct(pvals, &actpblk);
ENDnewActInst


BEGINparseSelectorAct
    int iMySQLPropErr = 0;
    CODESTARTparseSelectorAct;
    CODE_STD_STRING_REQUESTparseSelectorAct(1)
        /* first check if this config line is actually for us
         * The first test [*p == '>'] can be skipped if a module shall only
         * support the newer slection syntax [:modname:]. This is in fact
         * recommended for new modules. Please note that over time this part
         * will be handled by rsyslogd itself, but for the time being it is
         * a good compromise to do it at the module level.
         * rgerhards, 2007-10-15
         */
        if (*p == '>') {
        p++; /* eat '>' '*/
    }
    else if (!strncmp((char *)p, ":ommysql:", sizeof(":ommysql:") - 1)) {
        p += sizeof(":ommysql:") - 1; /* eat indicator sequence  (-1 because of '\0'!) */
    }
    else {
        ABORT_FINALIZE(RS_RET_CONFLINE_UNPROCESSED);
    }

    /* ok, if we reach this point, we have something for us */
    CHKiRet(createInstance(&pData));

    /* rger 2004-10-28: added support for MySQL
     * >server,dbname,userid,password
     * Now we read the MySQL connection properties
     * and verify that the properties are valid.
     */
    if (getSubString(&p, pData->dbsrv, MAXHOSTNAMELEN + 1, ',')) iMySQLPropErr++;
    if (*pData->dbsrv == '\0') iMySQLPropErr++;
    if (getSubString(&p, pData->dbname, _DB_MAXDBLEN + 1, ',')) iMySQLPropErr++;
    if (*pData->dbname == '\0') iMySQLPropErr++;
    if (getSubString(&p, pData->dbuid, _DB_MAXUNAMELEN + 1, ',')) iMySQLPropErr++;
    if (*pData->dbuid == '\0') iMySQLPropErr++;
    if (getSubString(&p, pData->dbpwd, _DB_MAXPWDLEN + 1, ';')) iMySQLPropErr++;
    /* now check for template
     * We specify that the SQL option must be present in the template.
     * This is for your own protection (prevent sql injection).
     */
    if (*(p - 1) == ';') --p; /* point back to the delimiter for cflineParseTemplateName */
    CHKiRet(cflineParseTemplateName(&p, *ppOMSR, 0, OMSR_RQD_TPL_OPT_SQL, (uchar *)" StdDBFmt"));

    /* If we detect invalid properties, we disable logging,
     * because right properties are vital at this place.
     * Retries make no sense.
     */
    if (iMySQLPropErr) {
        LogError(0, RS_RET_INVALID_PARAMS,
                 "Trouble with MySQL connection properties. "
                 "-MySQL logging disabled");
        ABORT_FINALIZE(RS_RET_INVALID_PARAMS);
    } else {
        pData->dbsrvPort = (unsigned)cs.iSrvPort; /* set configured port */
        pData->configfile = cs.pszMySQLConfigFile;
        pData->configsection = cs.pszMySQLConfigSection;
        pData->socket = NULL;
    }

    CODE_STD_FINALIZERparseSelectorAct
ENDparseSelectorAct


BEGINmodExit
    CODESTARTmodExit;
#ifdef HAVE_MYSQL_LIBRARY_INIT
    mysql_library_end();
#else
    mysql_server_end();
#endif
ENDmodExit


BEGINqueryEtryPt
    CODESTARTqueryEtryPt;
    CODEqueryEtryPt_STD_OMODTX_QUERIES;
    CODEqueryEtryPt_STD_OMOD8_QUERIES;
    CODEqueryEtryPt_STD_CONF2_OMOD_QUERIES;
ENDqueryEtryPt


/* Reset config variables for this module to default values.
 */
static rsRetVal resetConfigVariables(uchar __attribute__((unused)) * pp, void __attribute__((unused)) * pVal) {
    DEFiRet;
    cs.iSrvPort = 0; /* zero is the default port */
    free(cs.pszMySQLConfigFile);
    cs.pszMySQLConfigFile = NULL;
    free(cs.pszMySQLConfigSection);
    cs.pszMySQLConfigSection = NULL;
    RETiRet;
}

BEGINmodInit()
    CODESTARTmodInit;
    INITLegCnfVars;
    *ipIFVersProvided = CURR_MOD_IF_VERSION; /* we only support the current interface specification */
    CODEmodInit_QueryRegCFSLineHdlr INITChkCoreFeature(bCoreSupportsBatching, CORE_FEATURE_BATCHING);
    if (!bCoreSupportsBatching) {
        LogError(0, NO_ERRCODE, "ommysql: rsyslog core too old");
        ABORT_FINALIZE(RS_RET_ERR);
    }

    /* we need to init the MySQL library. If that fails, we cannot run */
    if (
#ifdef HAVE_MYSQL_LIBRARY_INIT
        mysql_library_init(0, NULL, NULL)
#else
        mysql_server_init(0, NULL, NULL)
#endif
    ) {
        LogError(0, NO_ERRCODE,
                 "ommysql: initializing mysql client failed, plugin "
                 "can not run");
        ABORT_FINALIZE(RS_RET_ERR);
    }

    /* register our config handlers */
    CHKiRet(omsdRegCFSLineHdlr((uchar *)"actionommysqlserverport", 0, eCmdHdlrInt, NULL, &cs.iSrvPort,
                               STD_LOADABLE_MODULE_ID));
    CHKiRet(omsdRegCFSLineHdlr((uchar *)"ommysqlconfigfile", 0, eCmdHdlrGetWord, NULL, &cs.pszMySQLConfigFile,
                               STD_LOADABLE_MODULE_ID));
    CHKiRet(omsdRegCFSLineHdlr((uchar *)"ommysqlconfigsection", 0, eCmdHdlrGetWord, NULL, &cs.pszMySQLConfigSection,
                               STD_LOADABLE_MODULE_ID));
    CHKiRet(omsdRegCFSLineHdlr((uchar *)"resetconfigvariables", 1, eCmdHdlrCustomHandler, resetConfigVariables, NULL,
                               STD_LOADABLE_MODULE_ID));
ENDmodInit
