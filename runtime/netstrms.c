/* SPDX-License-Identifier: Apache-2.0 */
/* netstrms.c
 *
 * Work on this module begun 2008-04-23 by Rainer Gerhards.
 *
 * Copyright 2008-2025 Rainer Gerhards and Adiscon GmbH.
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
#include <string.h>
#include <assert.h>
#include <errno.h>

#include "rsyslog.h"
#include "module-template.h"
#include "obj.h"
#include "nsd.h"
#include "netstrm.h"
#include "netstrms.h"
#include "rsconf.h"

MODULE_TYPE_LIB
MODULE_TYPE_NOKEEP;

/* static data */
DEFobjStaticHelpers;
DEFobjCurrIf(glbl) DEFobjCurrIf(netstrm)


    /* load our low-level driver. This must be done before any
     * driver-specific functions (allmost all...) can be carried
     * out. Note that the driver's .ifIsLoaded is correctly
     * initialized by calloc() and we depend on that.
     */
    static rsRetVal loadDrvr(netstrms_t *pThis) {
    DEFiRet;
    uchar *pBaseDrvrName;
    uchar szDrvrName[48]; /* 48 shall be large enough */

    pBaseDrvrName = pThis->pBaseDrvrName;
    if (pBaseDrvrName == NULL) /* if no drvr name is set, use system default */
        pBaseDrvrName = glbl.GetDfltNetstrmDrvr(runConf);
    if (snprintf((char *)szDrvrName, sizeof(szDrvrName), "lmnsd_%s", pBaseDrvrName) == sizeof(szDrvrName))
        ABORT_FINALIZE(RS_RET_DRVRNAME_TOO_LONG);
    CHKmalloc(pThis->pDrvrName = (uchar *)strdup((char *)szDrvrName));

    pThis->Drvr.ifVersion = nsdCURR_IF_VERSION;
    /* The pDrvrName+2 below is a hack to obtain the object name. It
     * safes us to have yet another variable with the name without "lm" in
     * front of it. If we change the module load interface, we may re-think
     * about this hack, but for the time being it is efficient and clean
     * enough. -- rgerhards, 2008-04-18
     */
    CHKiRet(obj.UseObj(__FILE__, szDrvrName + 2, szDrvrName, (void *)&pThis->Drvr));

finalize_it:
    if (iRet != RS_RET_OK) {
        if (pThis->pDrvrName != NULL) {
            free(pThis->pDrvrName);
            pThis->pDrvrName = NULL;
        }
    }
    RETiRet;
}


/* Standard-Constructor */
BEGINobjConstruct(netstrms) /* be sure to specify the object type also in END macro! */
ENDobjConstruct(netstrms)


/* Return the copy separately from its status so both mutable and const-qualified
 * fields receive NULL on allocation failure.
 */
static uchar *copyDriverString(const uchar *value, rsRetVal *status) {
    DEFiRet;
    uchar *copy;

    CHKmalloc(copy = (uchar *)strdup((const char *)value));
finalize_it:
    *status = iRet;
    return copy;
}


/* Return NULL so cleanup can clear the field as it releases the allocation. */
static uchar *freeDriverString(const uchar *value) {
    free((void *)value);
    return NULL;
}


/* destructor for the netstrms object */
BEGINobjDestruct(netstrms) /* be sure to specify the object type also in END and CODESTART macros! */
    CODESTARTobjDestruct(netstrms);
    /* and now we must release our driver, if we got one. We use the presence of
     * a driver name string as load indicator (because we also need that string
     * to release the driver
     */
    if (pThis->pDrvrName != NULL) {
        obj.ReleaseObj(__FILE__, pThis->pDrvrName + 2, pThis->pDrvrName, (void *)&pThis->Drvr);
        free(pThis->pDrvrName);
    }
    if (pThis->pszDrvrAuthMode != NULL) {
        free(pThis->pszDrvrAuthMode);
        pThis->pszDrvrAuthMode = NULL;
    }
    pThis->pszDrvrPermitExpiredCerts = freeDriverString(pThis->pszDrvrPermitExpiredCerts);
    free((void *)pThis->pszDrvrCAFile);
    pThis->pszDrvrCAFile = NULL;
    pThis->pszDrvrCRLFile = freeDriverString(pThis->pszDrvrCRLFile);
    free((void *)pThis->pszDrvrKeyFile);
    pThis->pszDrvrKeyFile = NULL;
    free((void *)pThis->pszDrvrCertFile);
    pThis->pszDrvrCertFile = NULL;
    if (pThis->pBaseDrvrName != NULL) {
        free(pThis->pBaseDrvrName);
        pThis->pBaseDrvrName = NULL;
    }
    pThis->gnutlsPriorityString = freeDriverString(pThis->gnutlsPriorityString);
    pThis->remoteSNI = freeDriverString(pThis->remoteSNI);
ENDobjDestruct(netstrms)


/* ConstructionFinalizer */
static rsRetVal netstrmsConstructFinalize(netstrms_t *pThis) {
    DEFiRet;
    ISOBJ_TYPE_assert(pThis, netstrms);
    iRet = loadDrvr(pThis);
    RETiRet;
}


static rsRetVal SetSynBacklog(netstrms_t *pThis, const int iSynBacklog) {
    DEFiRet;
    ISOBJ_TYPE_assert(pThis, netstrms);
    pThis->iSynBacklog = iSynBacklog;
    RETiRet;
}


/* set the base driver name. If the driver name
 * is set to NULL, the previously set name is deleted but
 * no name set again (which results in the system default being
 * used)-- rgerhards, 2008-05-05
 */
static rsRetVal SetDrvrName(netstrms_t *pThis, uchar *pszName) {
    DEFiRet;
    ISOBJ_TYPE_assert(pThis, netstrms);
    if (pThis->pBaseDrvrName != NULL) {
        free(pThis->pBaseDrvrName);
        pThis->pBaseDrvrName = NULL;
    }

    if (pszName != NULL) {
        CHKmalloc(pThis->pBaseDrvrName = (uchar *)strdup((char *)pszName));
    }
finalize_it:
    RETiRet;
}


/* set the driver's permitted peers -- rgerhards, 2008-05-19 */
static rsRetVal SetDrvrPermPeers(netstrms_t *pThis, permittedPeers_t *pPermPeers) {
    DEFiRet;
    ISOBJ_TYPE_assert(pThis, netstrms);
    pThis->pPermPeers = pPermPeers;
    RETiRet;
}
/* return the driver's permitted peers
 * We use non-standard calling conventions because it makes an awful lot
 * of sense here.
 * rgerhards, 2008-05-19
 */
static permittedPeers_t *GetDrvrPermPeers(netstrms_t *pThis) {
    ISOBJ_TYPE_assert(pThis, netstrms);
    return pThis->pPermPeers;
}


/* set the driver auth mode -- rgerhards, 2008-05-19 */
static rsRetVal SetDrvrAuthMode(netstrms_t *pThis, uchar *mode) {
    DEFiRet;
    ISOBJ_TYPE_assert(pThis, netstrms);
    CHKmalloc(pThis->pszDrvrAuthMode = (uchar *)strdup((char *)mode));
finalize_it:
    RETiRet;
}


/* return the driver auth mode
 * We use non-standard calling conventions because it makes an awful lot
 * of sense here.
 * rgerhards, 2008-05-19
 */
static uchar *GetDrvrAuthMode(netstrms_t *pThis) {
    ISOBJ_TYPE_assert(pThis, netstrms);
    return pThis->pszDrvrAuthMode;
}


/* Borrow the configured policy for handling expired certificates. */
static uchar *GetDrvrPermitExpiredCerts(netstrms_t *streams) {
    ISOBJ_TYPE_assert(streams, netstrms);
    return streams->pszDrvrPermitExpiredCerts;
}

/* An omitted policy leaves the current setting in place. */
static rsRetVal SetDrvrPermitExpiredCerts(netstrms_t *streams, uchar *policy) {
    rsRetVal iRet;
    ISOBJ_TYPE_assert(streams, netstrms);
    if (policy == NULL) return RS_RET_OK;

    streams->pszDrvrPermitExpiredCerts = copyDriverString(policy, &iRet);
    return iRet;
}

static rsRetVal SetDrvrTlsCAFile(netstrms_t *pThis, const uchar *mode) {
    DEFiRet;
    ISOBJ_TYPE_assert(pThis, netstrms);
    if (mode != NULL) {
        CHKmalloc(pThis->pszDrvrCAFile = (uchar *)strdup((char *)mode));
    }
finalize_it:
    RETiRet;
}

/* Keep the current revocation list path when no path is supplied. */
static rsRetVal SetDrvrTlsCRLFile(netstrms_t *streams, const uchar *path) {
    rsRetVal iRet;
    ISOBJ_TYPE_assert(streams, netstrms);
    if (path == NULL) return RS_RET_OK;

    streams->pszDrvrCRLFile = copyDriverString(path, &iRet);
    return iRet;
}

static rsRetVal SetDrvrTlsKeyFile(netstrms_t *pThis, const uchar *mode) {
    DEFiRet;
    ISOBJ_TYPE_assert(pThis, netstrms);
    if (mode != NULL) {
        CHKmalloc(pThis->pszDrvrKeyFile = (uchar *)strdup((char *)mode));
    }
finalize_it:
    RETiRet;
}

static rsRetVal SetDrvrTlsCertFile(netstrms_t *pThis, const uchar *mode) {
    DEFiRet;
    ISOBJ_TYPE_assert(pThis, netstrms);
    if (mode != NULL) {
        CHKmalloc(pThis->pszDrvrCertFile = (uchar *)strdup((char *)mode));
    }
finalize_it:
    RETiRet;
}


/* Store a copy of the caller's GnuTLS priority expression. */
static rsRetVal SetDrvrGnutlsPriorityString(netstrms_t *streams, uchar *expression) {
    rsRetVal iRet;
    ISOBJ_TYPE_assert(streams, netstrms);
    streams->gnutlsPriorityString = copyDriverString(expression, &iRet);
    return iRet;
}


static uchar *GetDrvrGnutlsPriorityString(netstrms_t *streams) {
    ISOBJ_TYPE_assert(streams, netstrms);
    return streams->gnutlsPriorityString;
}


/* set the driver mode -- rgerhards, 2008-04-30 */
static rsRetVal SetDrvrMode(netstrms_t *pThis, int iMode) {
    DEFiRet;
    ISOBJ_TYPE_assert(pThis, netstrms);
    pThis->iDrvrMode = iMode;
    RETiRet;
}


/* return the driver mode
 * We use non-standard calling conventions because it makes an awful lot
 * of sense here.
 * rgerhards, 2008-04-30
 */
static int GetDrvrMode(netstrms_t *pThis) {
    ISOBJ_TYPE_assert(pThis, netstrms);
    return pThis->iDrvrMode;
}


/* Pass the configured extended key usage policy through to the driver. */
static rsRetVal SetDrvrCheckExtendedKeyUsage(netstrms_t *streams, int checkUsage) {
    ISOBJ_TYPE_assert(streams, netstrms);
    streams->DrvrChkExtendedKeyUsage = checkUsage;
    return RS_RET_OK;
}


static int GetDrvrCheckExtendedKeyUsage(netstrms_t *streams) {
    ISOBJ_TYPE_assert(streams, netstrms);
    return streams->DrvrChkExtendedKeyUsage;
}


/* Record the driver's preference for certificate subject alternative names. */
static rsRetVal SetDrvrPrioritizeSAN(netstrms_t *streams, int preferSAN) {
    ISOBJ_TYPE_assert(streams, netstrms);
    streams->DrvrPrioritizeSan = preferSAN;
    return RS_RET_OK;
}


static int GetDrvrPrioritizeSAN(netstrms_t *streams) {
    ISOBJ_TYPE_assert(streams, netstrms);
    return streams->DrvrPrioritizeSan;
}

/* Store revocation checking as a boolean even for nonzero values other than one. */
static rsRetVal SetDrvrTlsRevocationCheck(netstrms_t *streams, int checkRevocation) {
    ISOBJ_TYPE_assert(streams, netstrms);
    streams->DrvrTlsRevocationCheck = checkRevocation != 0;
    return RS_RET_OK;
}

static int GetDrvrTlsRevocationCheck(netstrms_t *streams) {
    ISOBJ_TYPE_assert(streams, netstrms);
    return streams->DrvrTlsRevocationCheck;
}

/* Save the certificate chain depth for the driver to apply. */
static rsRetVal SetDrvrTlsVerifyDepth(netstrms_t *streams, int chainDepth) {
    ISOBJ_TYPE_assert(streams, netstrms);
    streams->DrvrVerifyDepth = chainDepth;
    return RS_RET_OK;
}

static int GetDrvrTlsVerifyDepth(netstrms_t *streams) {
    ISOBJ_TYPE_assert(streams, netstrms);
    return streams->DrvrVerifyDepth;
}

static const uchar *GetDrvrTlsCAFile(netstrms_t *pThis) {
    ISOBJ_TYPE_assert(pThis, netstrms);
    return pThis->pszDrvrCAFile;
}
static const uchar *GetDrvrTlsCRLFile(netstrms_t *streams) {
    ISOBJ_TYPE_assert(streams, netstrms);
    return streams->pszDrvrCRLFile;
}
static const uchar *GetDrvrTlsKeyFile(netstrms_t *pThis) {
    ISOBJ_TYPE_assert(pThis, netstrms);
    return pThis->pszDrvrKeyFile;
}
static const uchar *GetDrvrTlsCertFile(netstrms_t *pThis) {
    ISOBJ_TYPE_assert(pThis, netstrms);
    return pThis->pszDrvrCertFile;
}

/* Copy the server name override for future TLS connections. */
static rsRetVal SetDrvrRemoteSNI(netstrms_t *streams, uchar *serverName) {
    rsRetVal iRet;
    ISOBJ_TYPE_assert(streams, netstrms);
    streams->remoteSNI = copyDriverString(serverName, &iRet);
    return iRet;
}

static uchar *GetDrvrRemoteSNI(netstrms_t *streams) {
    ISOBJ_TYPE_assert(streams, netstrms);
    return streams->remoteSNI;
}

/* create an instance of a netstrm object. It is initialized with default
 * values. The current driver is used. The caller may set netstrm properties
 * and must call ConstructFinalize().
 */
static rsRetVal CreateStrm(netstrms_t *pThis, netstrm_t **ppStrm) {
    netstrm_t *pStrm = NULL;
    DEFiRet;

    CHKiRet(objUse(netstrm, DONT_LOAD_LIB));
    CHKiRet(netstrm.Construct(&pStrm));
    /* we copy over our driver structure. We could provide a pointer to
     * ourselves, but that costs some performance on each driver invocation.
     * As we already have hefty indirection (and thus performance toll), I
     * prefer to copy over the function pointers here. -- rgerhards, 2008-04-23
     */
    memcpy(&pStrm->Drvr, &pThis->Drvr, sizeof(pThis->Drvr));
    pStrm->pNS = pThis;

    *ppStrm = pStrm;

finalize_it:
    if (iRet != RS_RET_OK) {
        if (pStrm != NULL) netstrm.Destruct(&pStrm);
    }
    RETiRet;
}


/* queryInterface function */
BEGINobjQueryInterface(netstrms)
    CODESTARTobjQueryInterface(netstrms);
    if (pIf->ifVersion != netstrmsCURR_IF_VERSION) { /* check for current version, increment on each change */
        ABORT_FINALIZE(RS_RET_INTERFACE_NOT_SUPPORTED);
    }

    /* ok, we have the right interface, so let's fill it
     * Please note that we may also do some backwards-compatibility
     * work here (if we can support an older interface version - that,
     * of course, also affects the "if" above).
     */
    pIf->Construct = netstrmsConstruct;
    pIf->ConstructFinalize = netstrmsConstructFinalize;
    pIf->Destruct = netstrmsDestruct;
    pIf->CreateStrm = CreateStrm;
    pIf->SetSynBacklog = SetSynBacklog;
    pIf->SetDrvrName = SetDrvrName;
    pIf->SetDrvrMode = SetDrvrMode;
    pIf->GetDrvrMode = GetDrvrMode;
    pIf->SetDrvrAuthMode = SetDrvrAuthMode;
    pIf->GetDrvrAuthMode = GetDrvrAuthMode;
    pIf->SetDrvrPermitExpiredCerts = SetDrvrPermitExpiredCerts;
    pIf->GetDrvrPermitExpiredCerts = GetDrvrPermitExpiredCerts;
    pIf->SetDrvrGnutlsPriorityString = SetDrvrGnutlsPriorityString;
    pIf->GetDrvrGnutlsPriorityString = GetDrvrGnutlsPriorityString;
    pIf->SetDrvrPermPeers = SetDrvrPermPeers;
    pIf->GetDrvrPermPeers = GetDrvrPermPeers;
    pIf->SetDrvrCheckExtendedKeyUsage = SetDrvrCheckExtendedKeyUsage;
    pIf->GetDrvrCheckExtendedKeyUsage = GetDrvrCheckExtendedKeyUsage;
    pIf->SetDrvrPrioritizeSAN = SetDrvrPrioritizeSAN;
    pIf->GetDrvrPrioritizeSAN = GetDrvrPrioritizeSAN;
    pIf->SetDrvrTlsVerifyDepth = SetDrvrTlsVerifyDepth;
    pIf->SetDrvrTlsRevocationCheck = SetDrvrTlsRevocationCheck;
    pIf->GetDrvrTlsVerifyDepth = GetDrvrTlsVerifyDepth;
    pIf->GetDrvrTlsRevocationCheck = GetDrvrTlsRevocationCheck;
    pIf->SetDrvrRemoteSNI = SetDrvrRemoteSNI;
    pIf->GetDrvrRemoteSNI = GetDrvrRemoteSNI;
    pIf->GetDrvrTlsCAFile = GetDrvrTlsCAFile;
    pIf->GetDrvrTlsCRLFile = GetDrvrTlsCRLFile;
    pIf->GetDrvrTlsKeyFile = GetDrvrTlsKeyFile;
    pIf->GetDrvrTlsCertFile = GetDrvrTlsCertFile;
    pIf->SetDrvrTlsCAFile = SetDrvrTlsCAFile;
    pIf->SetDrvrTlsCRLFile = SetDrvrTlsCRLFile;
    pIf->SetDrvrTlsKeyFile = SetDrvrTlsKeyFile;
    pIf->SetDrvrTlsCertFile = SetDrvrTlsCertFile;
finalize_it:
ENDobjQueryInterface(netstrms)


/* exit our class */
BEGINObjClassExit(netstrms, OBJ_IS_LOADABLE_MODULE) /* CHANGE class also in END MACRO! */
    CODESTARTObjClassExit(netstrms);
    /* release objects we no longer need */
    objRelease(glbl, CORE_COMPONENT);
    objRelease(netstrm, DONT_LOAD_LIB);
ENDObjClassExit(netstrms)


/* Initialize the netstrms class. Must be called as the very first method
 * before anything else is called inside this class.
 * rgerhards, 2008-02-19
 */
BEGINAbstractObjClassInit(netstrms, 1, OBJ_IS_CORE_MODULE) /* class, version */
    /* request objects we use */
    CHKiRet(objUse(glbl, CORE_COMPONENT));

    /* set our own handlers */
ENDObjClassInit(netstrms)


/* --------------- here now comes the plumbing that makes as a library module --------------- */


BEGINmodExit
    CODESTARTmodExit;
    netstrmsClassExit();
    netstrmClassExit(); /* we use this object, so we must exit it after we are finished */
ENDmodExit


BEGINqueryEtryPt
    CODESTARTqueryEtryPt;
    CODEqueryEtryPt_STD_LIB_QUERIES;
ENDqueryEtryPt


BEGINmodInit()
    CODESTARTmodInit;
    *ipIFVersProvided = CURR_MOD_IF_VERSION; /* we only support the current interface specification */

    /* Initialize all classes that are in our module - this includes ourselfs */
    CHKiRet(netstrmClassInit(pModInfo));
    CHKiRet(netstrmsClassInit(pModInfo));
ENDmodInit
