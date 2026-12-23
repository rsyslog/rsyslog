/* SPDX-License-Identifier: Apache-2.0 */
/* var.c - a typeless variable class
 *
 * This class is used to represent variable values, which may have any type.
 * Among others, it will be used inside rsyslog's expression system, but
 * also internally at any place where a typeless variable is needed.
 *
 * Module begun 2008-02-20 by Rainer Gerhards, with some code taken
 * from the obj.c/.h files.
 *
 * Copyright 2007-2016 Rainer Gerhards and Adiscon GmbH.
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
#include <assert.h>

#include "rsyslog.h"
#include "obj.h"
#include "srUtils.h"
#include "var.h"

/* static data */
DEFobjStaticHelpers;


/* Standard-Constructor
 */
BEGINobjConstruct(var) /* be sure to specify the object type also in END macro! */
ENDobjConstruct(var)


/* ConstructionFinalizer
 * rgerhards, 2008-01-09
 */
static rsRetVal varConstructFinalize(var_t __attribute__((unused)) * pThis) {
    DEFiRet;

    ISOBJ_TYPE_assert(pThis, var);

    RETiRet;
}


/* destructor for the var object */
BEGINobjDestruct(var) /* be sure to specify the object type also in END and CODESTART macros! */
    CODESTARTobjDestruct(var);
    if (pThis->pcsName != NULL) rsCStrDestruct(&pThis->pcsName);
    if (pThis->varType == VARTYPE_STR) {
        if (pThis->val.pStr != NULL) rsCStrDestruct(&pThis->val.pStr);
    }
ENDobjDestruct(var)


/* DebugPrint support for the var object */
BEGINobjDebugPrint(var) /* be sure to specify the object type also in END and CODESTART macros! */
    CODESTARTobjDebugPrint(var);
    switch (pThis->varType) {
        case VARTYPE_STR:
            dbgoprint((obj_t*)pThis, "type: cstr, val '%s'\n", rsCStrGetSzStrNoNULL(pThis->val.pStr));
            break;
        case VARTYPE_NUMBER:
            dbgoprint((obj_t*)pThis, "type: number, val %lld\n", pThis->val.num);
            break;
        case VARTYPE_SYSLOGTIME:
        case VARTYPE_NONE:
        default:
            dbgoprint((obj_t*)pThis, "type %d currently not supported in debug output\n", pThis->varType);
            break;
    }
ENDobjDebugPrint(var)


/* queryInterface function
 * rgerhards, 2008-02-21
 */
BEGINobjQueryInterface(var)
    CODESTARTobjQueryInterface(var);
    if (pIf->ifVersion != varCURR_IF_VERSION) { /* check for current version, increment on each change */
        ABORT_FINALIZE(RS_RET_INTERFACE_NOT_SUPPORTED);
    }

    /* ok, we have the right interface, so let's fill it
     * Please note that we may also do some backwards-compatibility
     * work here (if we can support an older interface version - that,
     * of course, also affects the "if" above).
     */
    pIf->Construct = varConstruct;
    pIf->ConstructFinalize = varConstructFinalize;
    pIf->Destruct = varDestruct;
    pIf->DebugPrint = varDebugPrint;
finalize_it:
ENDobjQueryInterface(var)


/* Initialize the var class. Must be called as the very first method
 * before anything else is called inside this class.
 * rgerhards, 2008-02-19
 */
BEGINObjClassInit(var, 1, OBJ_IS_CORE_MODULE) /* class, version */
    /* request objects we use */

    /* now set our own handlers */
    OBJSetMethodHandler(objMethod_DEBUGPRINT, varDebugPrint);
    OBJSetMethodHandler(objMethod_CONSTRUCTION_FINALIZER, varConstructFinalize);
ENDObjClassInit(var)

/* vi:set ai:
 */
