/* SPDX-License-Identifier: GPL-3.0-or-later */

/* Concurrency & Locking
 * ---------------------
 * Each worker has its own PostgreSQL connection in wrkrInstanceData_t and is
 * the only user of it, so no locking is needed. execPgSQL() reads all results
 * of a statement before it returns; after an error it closes the connection,
 * so no statement is ever started while results of another one are pending.
 */
/* ompgsql.c
 * This is the implementation of the build-in output module for PgSQL.
 *
 * NOTE: read comments in module-template.h to understand how this file
 *       works!
 *
 * File begun on 2007-10-18 by sur5r (converted from ommysql.c)
 *
 * Copyright 2007-2018 Rainer Gerhards and Adiscon GmbH.
 *
 * The following link my be useful for the not-so-postgres literate
 * when setting up a test environment (on Fedora):
 * http://www.jboss.org/community/wiki/InstallPostgreSQLonFedora
 *
 * This file is part of rsyslog.
 *
 * Rsyslog is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * Rsyslog is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Rsyslog.  If not, see <http://www.gnu.org/licenses/>.
 *
 * A copy of the GPL can be found in the file "COPYING" in this distribution.
 */
#include "config.h"
#include "rsyslog.h"
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <signal.h>
#include <time.h>
#include <netdb.h>
#include <libpq-fe.h>
#include "conf.h"
#include "syslogd-types.h"
#include "srUtils.h"
#include "template.h"
#include "module-template.h"
#include "errmsg.h"
#include "parserif.h"
#include "statsobj.h"

MODULE_TYPE_OUTPUT;
MODULE_TYPE_NOKEEP;
MODULE_CNFNAME("ompgsql")


/* internal structures
 */
DEF_OMOD_STATIC_DATA;
DEFobjCurrIf(statsobj);
static statsobj_t *pgsqlStats;
STATSCOUNTER_DEF(pgsqlSubmitted, mutPgsqlSubmitted)
STATSCOUNTER_DEF(pgsqlCommitted, mutPgsqlCommitted)
STATSCOUNTER_DEF(pgsqlTransactions, mutPgsqlTransactions)
STATSCOUNTER_DEF(pgsqlFailed, mutPgsqlFailed)

typedef struct _instanceData {
    char *srv; /* IP or hostname of DB server*/
    char dbname[_DB_MAXDBLEN + 1]; /* DB name */
    char user[_DB_MAXUNAMELEN + 1]; /* DB user */
    char pass[_DB_MAXPWDLEN + 1]; /* DB user's password */
    char conninfo[_DB_MAXCONNINFOLEN + 1]; /* Connection parameters or URI */
    unsigned int trans_age;
    unsigned int trans_commit;
    unsigned short multi_row;
    int port;
    uchar *tpl; /* format template to use */
} instanceData;

typedef struct wrkrInstanceData {
    instanceData *pData;
    PGconn *f_hpgsql; /* handle to PgSQL */
} wrkrInstanceData_t;

/* action (instance) parameters */
static struct cnfparamdescr actpdescr[] = {
    {"server", eCmdHdlrGetWord, 0},  {"db", eCmdHdlrGetWord, 0},     {"user", eCmdHdlrGetWord, 0},
    {"uid", eCmdHdlrGetWord, 0},     {"pass", eCmdHdlrGetWord, 0},   {"pwd", eCmdHdlrGetWord, 0},
    {"multirows", eCmdHdlrInt, 0},   {"trans_size", eCmdHdlrInt, 0}, {"trans_age", eCmdHdlrInt, 0},
    {"serverport", eCmdHdlrInt, 0},  {"port", eCmdHdlrInt, 0},       {"template", eCmdHdlrGetWord, 0},
    {"conninfo", eCmdHdlrGetWord, 0}};


static struct cnfparamblk actpblk = {CNFPARAMBLK_VERSION, sizeof(actpdescr) / sizeof(struct cnfparamdescr), actpdescr};


BEGINinitConfVars /* (re)set config variables to default values */
    CODESTARTinitConfVars;
ENDinitConfVars


BEGINcreateInstance
    CODESTARTcreateInstance;
ENDcreateInstance

BEGINcreateWrkrInstance
    CODESTARTcreateWrkrInstance;
    pWrkrData->f_hpgsql = NULL;
ENDcreateWrkrInstance


BEGINisCompatibleWithFeature
    CODESTARTisCompatibleWithFeature;
    if (eFeat == sFEATURERepeatedMsgReduction) iRet = RS_RET_OK;
ENDisCompatibleWithFeature


/* The following function is responsible for closing a
 * PgSQL connection.
 */
static void closePgSQL(wrkrInstanceData_t *pWrkrData) {
    assert(pWrkrData != NULL);

    if (pWrkrData->f_hpgsql != NULL) { /* just to be on the safe side... */
        PQfinish(pWrkrData->f_hpgsql);
        pWrkrData->f_hpgsql = NULL;
    }
}

BEGINfreeInstance
    CODESTARTfreeInstance;
    free(pData->srv);
    free(pData->tpl);
ENDfreeInstance

BEGINfreeWrkrInstance
    CODESTARTfreeWrkrInstance;
    closePgSQL(pWrkrData);
ENDfreeWrkrInstance

BEGINdbgPrintInstInfo
    CODESTARTdbgPrintInstInfo;
    /* nothing special here */
ENDdbgPrintInstInfo


static rsRetVal connectPgSQL(wrkrInstanceData_t *pWrkrData, int quiet) {
    const instanceData *const pData = pWrkrData->pData;

    if (pWrkrData->f_hpgsql != NULL && PQstatus(pWrkrData->f_hpgsql) == CONNECTION_OK) {
        return RS_RET_OK;
    }
    closePgSQL(pWrkrData);

    if (pData->conninfo[0] != '\0') {
        pWrkrData->f_hpgsql = PQconnectdb(pData->conninfo);
    } else {
        char port[6];
        snprintf(port, sizeof(port), "%d", pData->port);
        pWrkrData->f_hpgsql = PQsetdbLogin(pData->srv, port, "-c standard_conforming_strings=on", NULL, pData->dbname,
                                           pData->user, pData->pass);
    }

    if (pWrkrData->f_hpgsql == NULL || PQstatus(pWrkrData->f_hpgsql) != CONNECTION_OK) {
        /* libpq connection diagnostics can quote parts of conninfo. */
        if (quiet) {
            dbgprintf("ompgsql: PostgreSQL connection attempt failed\n");
        } else {
            LogError(0, NO_ERRCODE, "ompgsql: PostgreSQL connection attempt failed");
        }
        closePgSQL(pWrkrData);
        return RS_RET_SUSPENDED;
    }

#ifdef HAVE_PGSSLINUSE
    const int sslInUse = PQsslInUse(pWrkrData->f_hpgsql);
#else
    const int sslInUse = PQgetssl(pWrkrData->f_hpgsql) != NULL;
#endif
    dbgprintf("ompgsql: PostgreSQL connection established (SSL in use: %d)\n", sslInUse);
    return RS_RET_OK;
}


static rsRetVal execPgSQL(wrkrInstanceData_t *pWrkrData, const char *sql, const char *operation) {
    PGconn *const conn = pWrkrData->f_hpgsql;
    PGresult *result = NULL;
    ExecStatusType status = PGRES_FATAL_ERROR;
    int complete = 0;
    /* Neither RETURNING rows nor asynchronous notifications are consumed
     * by this output. Release them as they arrive, including across queries. */
    if (PQsendQuery(conn, sql) && PQsetSingleRowMode(conn)) {
        for (;;) {
            result = PQgetResult(conn);
            PGnotify *notification;
            while ((notification = PQnotifies(conn)) != NULL) PQfreemem(notification);
            if (result == NULL) {
                if (complete && PQstatus(conn) == CONNECTION_OK) return RS_RET_OK;
                break;
            }
            status = PQresultStatus(result);
            if (status != PGRES_COMMAND_OK && status != PGRES_TUPLES_OK && status != PGRES_SINGLE_TUPLE) break;
            complete = status != PGRES_SINGLE_TUPLE;
            PQclear(result);
        }
    }

    const char *const sqlState = result == NULL ? NULL : PQresultErrorField(result, PG_DIAG_SQLSTATE);
    if (PQstatus(conn) != CONNECTION_OK) {
        LogError(0, NO_ERRCODE, "ompgsql: PostgreSQL connection lost during %s; outcome unknown", operation);
    } else if (sqlState != NULL) {
        LogError(0, NO_ERRCODE, "ompgsql: PostgreSQL %s failed (SQLSTATE %s)", operation, sqlState);
    } else {
        LogError(0, NO_ERRCODE, "ompgsql: PostgreSQL %s failed (%s)", operation, PQresStatus(status));
    }
    PQclear(result);

    /* Closing the session rolls back any open transaction. The action core decides
     * which messages to retry. A failed COMMIT may already have taken effect. */
    closePgSQL(pWrkrData);
    return RS_RET_SUSPENDED;
}


BEGINtryResume
    CODESTARTtryResume;
    iRet = connectPgSQL(pWrkrData, 1);
ENDtryResume


BEGINbeginTransaction
    CODESTARTbeginTransaction;
ENDbeginTransaction


BEGINcommitTransaction
    CODESTARTcommitTransaction;
    STATSCOUNTER_ADD(pgsqlSubmitted, mutPgsqlSubmitted, nParams);
    CHKiRet(connectPgSQL(pWrkrData, 0));
    CHKiRet(execPgSQL(pWrkrData, "BEGIN", "BEGIN"));
    for (unsigned i = 0; i < nParams; ++i) {
        CHKiRet(execPgSQL(pWrkrData, (const char *)actParam(pParams, 1, i, 0).param, "write"));
    }
    iRet = execPgSQL(pWrkrData, "COMMIT", "COMMIT");

finalize_it:
    if (iRet == RS_RET_OK) {
        STATSCOUNTER_ADD(pgsqlCommitted, mutPgsqlCommitted, nParams);
        STATSCOUNTER_INC(pgsqlTransactions, mutPgsqlTransactions);
    } else {
        STATSCOUNTER_INC(pgsqlFailed, mutPgsqlFailed);
    }
ENDcommitTransaction


static inline void setInstParamDefaults(instanceData *pData) {
    pData->srv = NULL;
    pData->tpl = NULL;
    pData->multi_row = 100;
    pData->trans_commit = 100;
    pData->trans_age = 60;
    pData->port = 5432;
    RS_COPY_LITERAL(pData->user, "postgres");
    RS_COPY_LITERAL(pData->pass, "postgres");
}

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
            free(pData->srv);
            CHKmalloc(pData->srv = es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "port")) {
            pData->port = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "serverport")) {
            pData->port = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "multirows")) {
            pData->multi_row = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "trans_size")) {
            pData->trans_commit = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "trans_age")) {
            pData->trans_age = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "db")) {
            cstr = es_str2cstr(pvals[i].val.d.estr, NULL);
            len = es_strlen(pvals[i].val.d.estr);
            if (len >= sizeof(pData->dbname) - 1) {
                parser_errmsg(
                    "ompgsql: db parameter longer than supported "
                    "maximum of %d characters",
                    (int)sizeof(pData->dbname) - 1);
                ABORT_FINALIZE(RS_RET_PARAM_ERROR);
            }
            memcpy(pData->dbname, cstr, len + 1);
            free(cstr);
        } else if (!strcmp(actpblk.descr[i].name, "user") || !strcmp(actpblk.descr[i].name, "uid")) {
            cstr = es_str2cstr(pvals[i].val.d.estr, NULL);
            len = es_strlen(pvals[i].val.d.estr);
            if (len >= sizeof(pData->user) - 1) {
                parser_errmsg(
                    "ompgsql: user/uid parameter longer than supported "
                    "maximum of %d characters",
                    (int)sizeof(pData->user) - 1);
                ABORT_FINALIZE(RS_RET_PARAM_ERROR);
            }
            memcpy(pData->user, cstr, len + 1);
            free(cstr);
        } else if (!strcmp(actpblk.descr[i].name, "pass") || !strcmp(actpblk.descr[i].name, "pwd")) {
            cstr = es_str2cstr(pvals[i].val.d.estr, NULL);
            len = es_strlen(pvals[i].val.d.estr);
            if (len >= sizeof(pData->pass) - 1) {
                parser_errmsg(
                    "ompgsql: pass/pwd parameter longer than supported "
                    "maximum of %d characters",
                    (int)sizeof(pData->pass) - 1);
                ABORT_FINALIZE(RS_RET_PARAM_ERROR);
            }
            memcpy(pData->pass, cstr, len + 1);
            free(cstr);
        } else if (!strcmp(actpblk.descr[i].name, "template")) {
            CHKmalloc(pData->tpl = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "conninfo")) {
            cstr = es_str2cstr(pvals[i].val.d.estr, NULL);
            len = es_strlen(pvals[i].val.d.estr);
            if (len >= sizeof(pData->conninfo) - 1) {
                parser_errmsg(
                    "ompgsql: conninfo parameter longer than supported "
                    "maximum of %d characters",
                    (int)sizeof(pData->conninfo) - 1);
                ABORT_FINALIZE(RS_RET_PARAM_ERROR);
            }
            memcpy(pData->conninfo, cstr, len + 1);
            free(cstr);
        } else {
            dbgprintf(
                "ompgsql: program error, non-handled "
                "param '%s'\n",
                actpblk.descr[i].name);
        }
    }

    if (strlen(pData->conninfo) == 0 && (pData->srv == NULL || pData->srv[0] == '\0' || strlen(pData->dbname) == 0)) {
        parser_errmsg("ompgsql: must provide conninfo or server and dbname");
        ABORT_FINALIZE(RS_RET_MISSING_CNFPARAMS);
    }

    if (pData->tpl == NULL) {
        CHKiRet(OMSRsetEntry(*ppOMSR, 0, (uchar *)strdup(" StdPgSQLFmt"), OMSR_RQD_TPL_OPT_SQL));
    } else {
        CHKiRet(OMSRsetEntry(*ppOMSR, 0, (uchar *)strdup((char *)pData->tpl), OMSR_RQD_TPL_OPT_SQL));
    }

    CODE_STD_FINALIZERnewActInst;
    cnfparamvalsDestruct(pvals, &actpblk);
ENDnewActInst

BEGINparseSelectorAct
    int iPgSQLPropErr = 0;
    char srv[MAXHOSTNAMELEN + 1] = "";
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

        if (!strncmp((char *)p, ":ompgsql:", sizeof(":ompgsql:") - 1)) p +=
        sizeof(":ompgsql:") - 1; /* eat indicator sequence (-1 because of '\0'!) */
    else ABORT_FINALIZE(RS_RET_CONFLINE_UNPROCESSED);

    /* ok, if we reach this point, we have something for us */
    if ((iRet = createInstance(&pData)) != RS_RET_OK) goto finalize_it;
    setInstParamDefaults(pData);

    /* sur5r 2007-10-18: added support for PgSQL
     * :ompgsql:server,dbname,userid,password
     * Now we read the PgSQL connection properties
     * and verify that the properties are valid.
     */
    if (getSubString(&p, srv, sizeof(srv), ',')) iPgSQLPropErr++;
    if (srv[0] == '\0')
        iPgSQLPropErr++;
    else
        CHKmalloc(pData->srv = strdup(srv));
    if (getSubString(&p, pData->dbname, _DB_MAXDBLEN + 1, ',')) iPgSQLPropErr++;
    if (*pData->dbname == '\0') iPgSQLPropErr++;
    if (getSubString(&p, pData->user, _DB_MAXUNAMELEN + 1, ',')) iPgSQLPropErr++;
    if (*pData->user == '\0') iPgSQLPropErr++;
    if (getSubString(&p, pData->pass, _DB_MAXPWDLEN + 1, ';')) iPgSQLPropErr++;
    /* now check for template
     * We specify that the SQL option must be present in the template.
     * This is for your own protection (prevent sql injection).
     */
    if (*(p - 1) == ';') {
        p--;
        CHKiRet(cflineParseTemplateName(&p, *ppOMSR, 0, OMSR_RQD_TPL_OPT_SQL, (uchar *)pData->tpl));
    } else {
        CHKiRet(cflineParseTemplateName(&p, *ppOMSR, 0, OMSR_RQD_TPL_OPT_SQL, (uchar *)" StdPgSQLFmt"));
    }

    /* If we detect invalid properties, we disable logging,
     * because right properties are vital at this place.
     * Retries make no sense.
     */
    if (iPgSQLPropErr) {
        LogError(0, RS_RET_INVALID_PARAMS,
                 "Trouble with PgSQL connection properties. "
                 "-PgSQL logging disabled");
        ABORT_FINALIZE(RS_RET_INVALID_PARAMS);
    }

    CODE_STD_FINALIZERparseSelectorAct
ENDparseSelectorAct

BEGINmodExit
    CODESTARTmodExit;
    statsobj.Destruct(&pgsqlStats);
    objRelease(statsobj, CORE_COMPONENT);
ENDmodExit


BEGINqueryEtryPt
    CODESTARTqueryEtryPt;
    CODEqueryEtryPt_STD_OMODTX_QUERIES;
    CODEqueryEtryPt_STD_OMOD8_QUERIES;
    CODEqueryEtryPt_STD_CONF2_OMOD_QUERIES;
/* CODEqueryEtryPt_TXIF_OMOD_QUERIES currently no TX support! */ /* we support the transactional interface! */
ENDqueryEtryPt


BEGINmodInit()
    CODESTARTmodInit;
    CHKiRet(objUse(statsobj, CORE_COMPONENT));
    CHKiRet(statsobj.Construct(&pgsqlStats));
    CHKiRet(statsobj.SetName(pgsqlStats, (uchar *)"ompgsql"));
    CHKiRet(statsobj.SetOrigin(pgsqlStats, (uchar *)"ompgsql"));
    STATSCOUNTER_INIT(pgsqlSubmitted, mutPgsqlSubmitted);
    STATSCOUNTER_INIT(pgsqlCommitted, mutPgsqlCommitted);
    STATSCOUNTER_INIT(pgsqlTransactions, mutPgsqlTransactions);
    STATSCOUNTER_INIT(pgsqlFailed, mutPgsqlFailed);
    CHKiRet(
        statsobj.AddCounter(pgsqlStats, (uchar *)"submitted", ctrType_IntCtr, CTR_FLAG_RESETTABLE, &pgsqlSubmitted));
    CHKiRet(
        statsobj.AddCounter(pgsqlStats, (uchar *)"committed", ctrType_IntCtr, CTR_FLAG_RESETTABLE, &pgsqlCommitted));
    CHKiRet(statsobj.AddCounter(pgsqlStats, (uchar *)"transactions", ctrType_IntCtr, CTR_FLAG_RESETTABLE,
                                &pgsqlTransactions));
    CHKiRet(statsobj.AddCounter(pgsqlStats, (uchar *)"failed", ctrType_IntCtr, CTR_FLAG_RESETTABLE, &pgsqlFailed));
    CHKiRet(statsobj.ConstructFinalize(pgsqlStats));
    INITLegCnfVars;
    *ipIFVersProvided = CURR_MOD_IF_VERSION; /* we only support the current interface specification */
    CODEmodInit_QueryRegCFSLineHdlr INITChkCoreFeature(bCoreSupportsBatching, CORE_FEATURE_BATCHING);
    if (!bCoreSupportsBatching) {
        LogError(0, NO_ERRCODE, "ompgsql: rsyslog core too old");
        ABORT_FINALIZE(RS_RET_ERR);
    }
ENDmodInit

/* vi:set ai: */
