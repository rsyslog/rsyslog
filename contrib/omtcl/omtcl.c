/* SPDX-License-Identifier: Apache-2.0 */

/* omtcl.c
 * invoke a tcl procedure for every message
 *
 * Concurrency & Locking
 * - All Tcl calls (interpreter creation, script loading, command evaluation
 *   and cleanup) run under the module-wide tclLock. The interpreter of an
 *   action is shared by its workers, and the linked Tcl may not be built
 *   thread-safe, so calls are serialized across all omtcl actions.
 * - doAction stays cancellable, so a procedure that blocks cannot stall
 *   shutdown; a cancellation cleanup handler releases tclLock.
 *
 * NOTE: read comments in module-template.h for more specifics!
 *
 * File begun on 2016-05-16 by fcr
 *
 * Copyright 2016 Francisco Castro <fcr@adinet.com.uy>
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
/* work around gcc-7 build problems - acceptable for contributed module */
#pragma GCC diagnostic ignored "-Wundef"

#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <signal.h>
#include <errno.h>
#include <unistd.h>
#include "conf.h"
#include "syslogd-types.h"
#include "srUtils.h"
#include "template.h"
#include "module-template.h"
#include "errmsg.h"
#include "cfsysline.h"
#include "tcl.h"
#include <pthread.h>

MODULE_TYPE_OUTPUT;
MODULE_TYPE_NOKEEP;

DEF_OMOD_STATIC_DATA;

/* Legacy actions share their interpreter and may use a non-threaded Tcl. */
static pthread_mutex_t tclLock = PTHREAD_MUTEX_INITIALIZER;

typedef struct _instanceData {
    Tcl_Interp *interp;
    Tcl_Obj *cmdName;
} instanceData;

typedef struct wrkrInstanceData {
    instanceData *pData;
} wrkrInstanceData_t;

BEGINinitConfVars
    CODESTARTinitConfVars;
ENDinitConfVars

BEGINcreateInstance
    CODESTARTcreateInstance;
    pthread_mutex_lock(&tclLock);
    pData->interp = Tcl_CreateInterp();
    pthread_mutex_unlock(&tclLock);
    pData->cmdName = NULL;
ENDcreateInstance

BEGINcreateWrkrInstance
    CODESTARTcreateWrkrInstance;
ENDcreateWrkrInstance

BEGINisCompatibleWithFeature
    CODESTARTisCompatibleWithFeature;
/* not compatible with message reduction */
ENDisCompatibleWithFeature

BEGINfreeInstance
    CODESTARTfreeInstance;
    pthread_mutex_lock(&tclLock);
    if (pData->cmdName != NULL) Tcl_DecrRefCount(pData->cmdName);
    Tcl_DeleteInterp(pData->interp);
    pthread_mutex_unlock(&tclLock);
ENDfreeInstance

BEGINfreeWrkrInstance
    CODESTARTfreeWrkrInstance;
ENDfreeWrkrInstance

BEGINdbgPrintInstInfo
    CODESTARTdbgPrintInstInfo;
ENDdbgPrintInstInfo

BEGINtryResume
    CODESTARTtryResume;
ENDtryResume

/* cancellation cleanup: a worker cancelled while a Tcl procedure blocks must
 * not leave tclLock held */
static void unlockTcl(void __attribute__((unused)) * arg) {
    pthread_mutex_unlock(&tclLock);
}

/* Evaluate the configured Tcl command for one message while holding tclLock.
 * Kept out of doAction so that no rsRetVal (iRet) lives across the setjmp
 * that glibc's pthread_cleanup_push() may expand to (-Wclobbered).
 * Returns the Tcl result code.
 */
static int evalTclLocked(instanceData *const pData, const char *const msg) {
    Tcl_Obj *objv[2];
    volatile int rc = TCL_ERROR;
    pthread_mutex_lock(&tclLock);
    pthread_cleanup_push(unlockTcl, NULL);
    objv[0] = pData->cmdName;
    objv[1] = Tcl_NewStringObj(msg, -1);
    Tcl_IncrRefCount(objv[1]);
    rc = Tcl_EvalObjv(pData->interp, 2, objv, 0);
    if (rc != TCL_OK) {
        DBGPRINTF("omtcl: %s", Tcl_GetStringResult(pData->interp));
    }
    Tcl_DecrRefCount(objv[1]);
    pthread_cleanup_pop(1);
    return rc;
}

BEGINdoAction
    CODESTARTdoAction;
    if (evalTclLocked(pWrkrData->pData, (const char *)ppString[0]) != TCL_OK) {
        iRet = RS_RET_ERR;
    }
ENDdoAction

BEGINparseSelectorAct
    char fileName[PATH_MAX + 1];
    char buffer[4096];
    CODESTARTparseSelectorAct;
    CODE_STD_STRING_REQUESTparseSelectorAct(1) if (strncmp((char *)p, ":omtcl:", sizeof(":omtcl:") - 1)) {
        ABORT_FINALIZE(RS_RET_CONFLINE_UNPROCESSED);
    }
    p += sizeof(":omtcl:") - 1;

    if (getSubString(&p, fileName, PATH_MAX + 1, ',') || getSubString(&p, buffer, 4096, ';') || !strlen(buffer)) {
        LogError(0, RS_RET_INVALID_PARAMS, "Invalid OmTcl parameters");
        ABORT_FINALIZE(RS_RET_INVALID_PARAMS);
    }

    if (*(p - 1) == ';') --p;

    CHKiRet(cflineParseTemplateName(&p, *ppOMSR, 0, 0, (uchar *)"RSYSLOG_FileFormat"));

    CHKiRet(createInstance(&pData));
    pthread_mutex_lock(&tclLock);
    pData->cmdName = Tcl_NewStringObj(buffer, -1);
    Tcl_IncrRefCount(pData->cmdName);

    // TODO parse arguments: file,procname
    if (Tcl_EvalFile(pData->interp, fileName) == TCL_ERROR) {
        LogError(0, RS_RET_CONFIG_ERROR, "Loading Tcl script: %s", Tcl_GetStringResult(pData->interp));
        iRet = RS_RET_CONFIG_ERROR;
    }
    pthread_mutex_unlock(&tclLock);

    CODE_STD_FINALIZERparseSelectorAct
ENDparseSelectorAct

BEGINmodExit
    CODESTARTmodExit;
ENDmodExit


BEGINqueryEtryPt
    CODESTARTqueryEtryPt;
    CODEqueryEtryPt_STD_OMOD_QUERIES;
    CODEqueryEtryPt_STD_OMOD8_QUERIES;
ENDqueryEtryPt


BEGINmodInit()
    CODESTARTmodInit;
    INITLegCnfVars;
    *ipIFVersProvided = CURR_MOD_IF_VERSION; /* we only support the current interface specification */
    CODEmodInit_QueryRegCFSLineHdlr DBGPRINTF("omtcl: module compiled with rsyslog version %s.\n", VERSION);

ENDmodInit
