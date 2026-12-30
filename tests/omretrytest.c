/* SPDX-License-Identifier: Apache-2.0
 * Test output for action transaction handling. Reject record zero
 * permanently and suspend on record two. Report attempts separately
 * so tests can check retry counts and successful follow-up commits. */
#include "config.h"
#include "rsyslog.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "conf.h"
#include "syslogd-types.h"
#include "srUtils.h"
#include "template.h"
#include "module-template.h"
#include "errmsg.h"
#include "cfsysline.h"

MODULE_TYPE_OUTPUT;
MODULE_TYPE_NOKEEP;
MODULE_CNFNAME("omretrytest")
DEF_OMOD_STATIC_DATA;

typedef struct {
    int unused;
} instanceData;
typedef struct {
    instanceData *pData;
    int reject;
    int retried;
    int refused;
} wrkrInstanceData_t;

BEGINcreateInstance
    CODESTARTcreateInstance;
ENDcreateInstance
BEGINcreateWrkrInstance
    CODESTARTcreateWrkrInstance;
ENDcreateWrkrInstance
BEGINfreeWrkrInstance
    CODESTARTfreeWrkrInstance;
ENDfreeWrkrInstance
BEGINfreeInstance
    CODESTARTfreeInstance;
ENDfreeInstance
BEGINdbgPrintInstInfo
    CODESTARTdbgPrintInstInfo;
ENDdbgPrintInstInfo
BEGINisCompatibleWithFeature
    CODESTARTisCompatibleWithFeature;
    (void)eFeat;
ENDisCompatibleWithFeature
BEGINtryResume
    CODESTARTtryResume;
    if (getenv("RSYSLOG_TEST_RESUME_ERROR")) iRet = RS_RET_ERR;
    if (getenv("RSYSLOG_TEST_UNAVAILABLE")) iRet = RS_RET_SUSPENDED;
ENDtryResume

BEGINbeginTransaction
    CODESTARTbeginTransaction;
    if (getenv("RSYSLOG_TEST_UNAVAILABLE")) iRet = RS_RET_SUSPENDED;
    /* refuse only the first transaction, like a server which is not yet up */
    if (getenv("RSYSLOG_TEST_REFUSE_FIRST_BEGIN") && !pWrkrData->refused++) iRet = RS_RET_SUSPENDED;
    pWrkrData->reject = 0;
ENDbeginTransaction
BEGINdoAction
    CODESTARTdoAction;
    if (getenv("RSYSLOG_TEST_REFUSE_FIRST_BEGIN")) {
        FILE *file = fopen(getenv("RSYSLOG_OUT_LOG"), "a");
        if (file == NULL) return RS_RET_ERR;
        const char *number = strstr((char *)ppString[0], "msgnum:") + 7;
        fprintf(file, "%.8s\n", number);
        fclose(file);
        return RS_RET_DEFER_COMMIT;
    }
    if (getenv("RSYSLOG_TEST_PARTIAL")) {
        FILE *file = fopen(getenv("RSYSLOG_OUT_LOG"), "a");
        if (file == NULL) return RS_RET_ERR;
        const char *number = strstr((char *)ppString[0], "msgnum:") + 7;
        fprintf(file, "%.8s\n", number);
        fclose(file);
        if (number[7] == '3' && !pWrkrData->retried++) return RS_RET_SUSPENDED;
        return number[7] == '2' ? RS_RET_PREVIOUS_COMMITTED : RS_RET_DEFER_COMMIT;
    }
    if (strstr((char *)ppString[0], "msgnum:00000000:")) pWrkrData->reject = 1;
    if (strstr((char *)ppString[0], "msgnum:00000002:")) pWrkrData->reject = 2;
    iRet = RS_RET_DEFER_COMMIT;
ENDdoAction
BEGINendTransaction
    CODESTARTendTransaction;
    if (pWrkrData->reject == 1) {
        iRet = RS_RET_ERR;
    } else {
        const char *path = getenv("RSYSLOG_OUT_LOG");
        FILE *out = path ? fopen(path, "a") : NULL;
        if (out) {
            fputs(pWrkrData->reject ? "suspended\n" : "committed\n", out);
            fclose(out);
        }
        if (pWrkrData->reject) iRet = RS_RET_SUSPENDED;
    }
ENDendTransaction

BEGINnewActInst
    CODESTARTnewActInst;
    (void)lst;
    CHKiRet(createInstance(&pData));
    CODE_STD_STRING_REQUESTnewActInst(2);
    CHKiRet(OMSRsetEntry(*ppOMSR, 0, (uchar *)strdup("RSYSLOG_FileFormat"), OMSR_NO_RQD_TPL_OPTS));
    CHKiRet(OMSRsetEntry(*ppOMSR, 1, (uchar *)strdup("RSYSLOG_TraditionalFileFormat"), OMSR_NO_RQD_TPL_OPTS));
    CODE_STD_FINALIZERnewActInst;
ENDnewActInst
NO_LEGACY_CONF_parseSelectorAct

    BEGINmodExit CODESTARTmodExit;
ENDmodExit
BEGINqueryEtryPt
    CODESTARTqueryEtryPt;
    CODEqueryEtryPt_STD_OMOD_QUERIES;
    CODEqueryEtryPt_STD_OMOD8_QUERIES;
    CODEqueryEtryPt_STD_CONF2_CNFNAME_QUERIES;
    CODEqueryEtryPt_STD_CONF2_OMOD_QUERIES;
    CODEqueryEtryPt_TXIF_OMOD_QUERIES;
ENDqueryEtryPt
BEGINmodInit()
    CODESTARTmodInit;
    *ipIFVersProvided = CURR_MOD_IF_VERSION;
ENDmodInit
