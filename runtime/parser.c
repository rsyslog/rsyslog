/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* parser.c
 * This module contains functions for message parsers. It still needs to be
 * converted into an object (and much extended).
 *
 * Module begun 2008-10-09 by Rainer Gerhards (based on previous code from syslogd.c)
 *
 * Copyright 2008-2021 Rainer Gerhards and Adiscon GmbH.
 *
 * This file is part of the rsyslog runtime library.
 *
 * The rsyslog runtime library is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * The rsyslog runtime library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public License
 * along with the rsyslog runtime library.  If not, see <http://www.gnu.org/licenses/>.
 *
 * A copy of the GPL can be found in the file "COPYING" in this distribution.
 * A copy of the LGPL can be found in the file "COPYING.LESSER" in this distribution.
 */
#include "config.h"
#include <stdlib.h>
#include <ctype.h>
#include <string.h>
#include <assert.h>
#include <zlib.h>

#include "rsyslog.h"
#include "dirty.h"
#include "msg.h"
#include "obj.h"
#include "datetime.h"
#include "errmsg.h"
#include "parser.h"
#include "ruleset.h"
#include "unicode-helper.h"
#include "dirty.h"
#include "cfsysline.h"

/* some defines */
#define DEFUPRI (LOG_USER | LOG_NOTICE)

/* definitions for objects we access */
DEFobjStaticHelpers;
DEFobjCurrIf(glbl) DEFobjCurrIf(datetime) DEFobjCurrIf(ruleset)

    /* static data */

    static char hexdigit[16] = {'0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'A', 'B', 'C', 'D', 'E', 'F'};

BEGINobjDestruct(parser) /* be sure to specify the object type also in END and CODESTART macros! */
    CODESTARTobjDestruct(parser);
    DBGPRINTF("destructing parser '%s'\n", pThis->pName);
    if (pThis->pInst != NULL) {
        pThis->pModule->mod.pm.freeParserInst(pThis->pInst);
    }
    free(pThis->pName);
ENDobjDestruct(parser)

/* destruct a parser list. The list elements are destroyed, but the parser objects
 * themselves are not modified. (That is done at a late stage during rsyslogd
 * shutdown and need not be considered here.)
 */
static rsRetVal DestructParserList(parserList_t **ppListRoot) {
    parserList_t *pParsLst;
    parserList_t *pParsLstDel;

    pParsLst = *ppListRoot;
    while (pParsLst != NULL) {
        pParsLstDel = pParsLst;
        pParsLst = pParsLst->pNext;
        free(pParsLstDel);
    }
    *ppListRoot = NULL;
    return RS_RET_OK;
}


/* Add a parser to the list. We use a VERY simple and ineffcient algorithm,
 * but it is employed only for a few milliseconds during config processing. So
 * I prefer to keep it very simple and with simple data structures. Unfortunately,
 * we need to preserve the order, but I don't like to add a tail pointer as that
 * would require a container object. So I do the extra work to skip to the tail
 * when adding elements...
 * rgerhards, 2009-11-03
 */
static rsRetVal AddParserToList(parserList_t **ppListRoot, parser_t *pParser) {
    parserList_t *pThis;
    parserList_t *pTail;
    DEFiRet;

    CHKmalloc(pThis = malloc(sizeof(parserList_t)));
    pThis->pParser = pParser;
    pThis->pNext = NULL;

    if (*ppListRoot == NULL) {
        pThis->pNext = *ppListRoot;
        *ppListRoot = pThis;
    } else {
        /* find tail first */
        for (pTail = *ppListRoot; pTail->pNext != NULL; pTail = pTail->pNext) /* just search, do nothing else */
            ;
        /* add at tail */
        pTail->pNext = pThis;
    }
    DBGPRINTF("DDDDD: added parser '%s' to list %p\n", pParser->pName, ppListRoot);
finalize_it:
    RETiRet;
}

void printParserList(parserList_t *pList) {
    while (pList != NULL) {
        dbgprintf("parser: %s\n", pList->pParser->pName);
        pList = pList->pNext;
    }
}

/* find a parser based on the provided name */
static rsRetVal FindParser(parserList_t *pParserListRoot, parser_t **ppParser, uchar *pName) {
    parserList_t *pThis;
    DEFiRet;

    for (pThis = pParserListRoot; pThis != NULL; pThis = pThis->pNext) {
        if (ustrcmp(pThis->pParser->pName, pName) == 0) {
            *ppParser = pThis->pParser;
            FINALIZE; /* found it, iRet still eq. OK! */
        }
    }

    iRet = RS_RET_PARSER_NOT_FOUND;

finalize_it:
    RETiRet;
}


/* --- END helper functions for parser list handling --- */

/* Add a an already existing parser to the default list. As usual, order
 * of calls is important (most importantly, that means the legacy parser,
 * which can process everything, MUST be added last!).
 * rgerhards, 2009-11-04
 */
static rsRetVal AddDfltParser(uchar *pName) {
    parser_t *pParser;
    DEFiRet;

    CHKiRet(FindParser(loadConf->parsers.pParsLstRoot, &pParser, pName));
    CHKiRet(AddParserToList(&loadConf->parsers.pDfltParsLst, pParser));
    DBGPRINTF("Parser '%s' added to default parser set.\n", pName);

finalize_it:
    RETiRet;
}


/* set the parser name - string is copied over, call can continue to use it,
 * but must free it if desired.
 */
static rsRetVal SetName(parser_t *pThis, uchar *name) {
    DEFiRet;

    ISOBJ_TYPE_assert(pThis, parser);
    assert(name != NULL);

    if (pThis->pName != NULL) {
        free(pThis->pName);
        pThis->pName = NULL;
    }

    CHKmalloc(pThis->pName = ustrdup(name));

finalize_it:
    RETiRet;
}


/* set a pointer to "our" module. Note that no module
 * pointer must already be set.
 */
static rsRetVal SetModPtr(parser_t *pThis, modInfo_t *pMod) {
    ISOBJ_TYPE_assert(pThis, parser);
    assert(pMod != NULL);
    assert(pThis->pModule == NULL);
    pThis->pModule = pMod;
    return RS_RET_OK;
}


/* Specify if we should do standard PRI parsing before we pass the data
 * down to the parser module.
 */
static rsRetVal SetDoPRIParsing(parser_t *pThis, int bDoIt) {
    ISOBJ_TYPE_assert(pThis, parser);
    pThis->bDoPRIParsing = bDoIt;
    return RS_RET_OK;
}


BEGINobjConstruct(parser) /* be sure to specify the object type also in END macro! */
ENDobjConstruct(parser)

/* ConstructionFinalizer. The most important chore is to add the parser object
 * to our global list of available parsers.
 * rgerhards, 2009-11-03
 */
static rsRetVal parserConstructFinalize(parser_t *pThis) {
    DEFiRet;

    ISOBJ_TYPE_assert(pThis, parser);
    CHKiRet(AddParserToList(&loadConf->parsers.pParsLstRoot, pThis));
    DBGPRINTF("Parser '%s' added to list of available parsers.\n", pThis->pName);

finalize_it:
    RETiRet;
}


/* construct a parser object via a pointer to the parser module
 * and the name. This is a separate function because we need it
 * in multiple spots inside the code.
 */
rsRetVal parserConstructViaModAndName(modInfo_t *__restrict__ pMod, uchar *const __restrict__ pName, void *pInst) {
    rsRetVal localRet;
    parser_t *pParser = NULL;
    DEFiRet;

    if (pInst == NULL && pMod->mod.pm.newParserInst != NULL) {
        /* this happens for the default instance on ModLoad time */
        CHKiRet(pMod->mod.pm.newParserInst(NULL, &pInst));
    }
    CHKiRet(parserConstruct(&pParser));
    /* check some features */
    localRet = pMod->isCompatibleWithFeature(sFEATUREAutomaticSanitazion);
    if (localRet == RS_RET_OK) {
        pParser->bDoSanitazion = RSTRUE;
    }
    localRet = pMod->isCompatibleWithFeature(sFEATUREAutomaticPRIParsing);
    if (localRet == RS_RET_OK) {
        CHKiRet(SetDoPRIParsing(pParser, RSTRUE));
    }

    CHKiRet(SetName(pParser, pName));
    CHKiRet(SetModPtr(pParser, pMod));
    pParser->pInst = pInst;
    CHKiRet(parserConstructFinalize(pParser));
finalize_it:
    if (iRet != RS_RET_OK) free(pParser);
    RETiRet;
}

static void warnLegacyCompressionUse(void) {
    LogMsg(0, NO_ERRCODE, LOG_WARNING,
           "parser: received legacy single-message z compression; this historic compatibility mode is not "
           "recommended for new configurations. Use matching stream compression or uncompressed transport.");
}

static void warnLegacyCompressionFraming(void) {
    LogMsg(0, NO_ERRCODE, LOG_WARNING,
           "parser: legacy z compression received without octet-counted TCP framing; binary compressed data "
           "can contain LF bytes and split records. Use octet-counted framing for legacy z records.");
}

/* uncompress a received message if it is compressed.
 * pMsg->pszRawMsg buffer is updated.
 * rgerhards, 2008-10-09
 */
static rsRetVal uncompressMessage(smsg_t *pMsg) {
    static pthread_once_t legacy_compression_warning = PTHREAD_ONCE_INIT;
    static pthread_once_t legacy_framing_warning = PTHREAD_ONCE_INIT;
    static unsigned int empty_msg_err_rate_limiter = 0;
    static pthread_mutex_t mut_empty_msg_err_rate_limiter = PTHREAD_MUTEX_INITIALIZER;
    DEFiRet;
    uchar *deflateBuf = NULL;
    uLongf iLenDefBuf;
    uchar *pszMsg;
    size_t lenMsg;

    assert(pMsg != NULL);
    pszMsg = pMsg->pszRawMsg;
    lenMsg = pMsg->iLenRawMsg;

    /* we first need to check if we have a compressed record. If so,
     * we must decompress it.
     */
    if (lenMsg > 0 && *pszMsg == 'z' && runConf->globals.bSupportCompressionExtension &&
        !(pMsg->msgFlags & NO_LEGACY_Z_DECOMPRESS)) { /* compressed data present? */
        pthread_once(&legacy_compression_warning, warnLegacyCompressionUse);
        if (pMsg->msgFlags & TCP_NON_OCTET_COUNTED) {
            pthread_once(&legacy_framing_warning, warnLegacyCompressionFraming);
        }
        /* we have compressed data, so let's deflate it. We support a maximum
         * message size of iMaxLine. If it is larger, an error message is logged
         * and the message is dropped. We do NOT try to decompress larger messages
         * as such might be used for denial of service. It might happen to later
         * builds that such functionality be added as an optional, operator-configurable
         * feature.
         */
        int ret;
        iLenDefBuf = glbl.GetMaxLine(runConf);
        CHKmalloc(deflateBuf = malloc(iLenDefBuf + 1));
        ret = uncompress((uchar *)deflateBuf, &iLenDefBuf, (uchar *)pszMsg + 1, lenMsg - 1);
        DBGPRINTF("Compressed message uncompressed with status %d, length: new %ld, old %d.\n", ret, (long)iLenDefBuf,
                  (int)(lenMsg - 1));
        /* Now check if the uncompression worked. If not, there is not much we can do. In
         * that case, we log an error message but ignore the message itself. Storing the
         * compressed text is dangerous, as it contains control characters. So we do
         * not do this. If someone would like to have a copy, this code here could be
         * modified to do a hex-dump of the buffer in question. We do not include
         * this functionality right now.
         * rgerhards, 2006-12-07
         */
        if (ret != Z_OK) {
            LogError(0, NO_ERRCODE,
                     "Uncompression of a message failed with return code %d "
                     "- enable debug logging if you need further information. "
                     "Message ignored.",
                     ret);
            FINALIZE; /* unconditional exit, nothing left to do... */
        }
        if (iLenDefBuf == 0) {
            int shouldLog = 0;
            pthread_mutex_lock(&mut_empty_msg_err_rate_limiter);
            if (empty_msg_err_rate_limiter < 1000) {
                ++empty_msg_err_rate_limiter;
                shouldLog = 1;
            }
            pthread_mutex_unlock(&mut_empty_msg_err_rate_limiter);
            if (shouldLog) {
                LogError(0, NO_ERRCODE, "legacy zlib decompression produced an empty message; discarding");
            }
            DBGPRINTF("legacy zlib decompression produced an empty message; discarding\n");
            ABORT_FINALIZE(RS_RET_EMPTY_MSG);
        }
        MsgSetRawMsg(pMsg, (char *)deflateBuf, iLenDefBuf);
    }
finalize_it:
    if (deflateBuf != NULL) free(deflateBuf);

    RETiRet;
}


/* sanitize a received message
 * if a message gets to large during sanitization, it is truncated. This is
 * as specified in the upcoming syslog RFC series.
 * rgerhards, 2008-10-09
 * We check if we have a NUL character at the very end of the
 * message. This seems to be a frequent problem with a number of senders.
 * So I have now decided to drop these NULs. However, if they are intentional,
 * that may cause us some problems, e.g. with syslog-sign. On the other hand,
 * current code always has problems with intentional NULs (as it needs to escape
 * them to prevent problems with the C string libraries), so that does not
 * really matter. Just to be on the save side, we'll log destruction of such
 * NULs in the debug log.
 * rgerhards, 2007-09-14
 */
static rsRetVal SanitizeMsg(smsg_t *pMsg) {
    DEFiRet;
    uchar *pszMsg;
    uchar *pDst; /* destination for copy job */
    size_t lenMsg;
    size_t iSrc;
    size_t iDst;
    size_t iMaxLine;
    size_t maxDest;
    size_t iFirstSanitize;
    uchar pc;
    sbool bUpdatedLen = RSFALSE;
    uchar szSanBuf[32 * 1024]; /* buffer used for sanitizing a string */

    assert(pMsg != NULL);
    if (pMsg->iLenRawMsg == 0) ABORT_FINALIZE(RS_RET_EMPTY_MSG);

    pszMsg = pMsg->pszRawMsg;
    lenMsg = pMsg->iLenRawMsg;

    /* remove NUL character at end of message (see comment in function header)
     * Note that we do not need to add a NUL character in this case, because it
     * is already present ;)
     */
    if (pszMsg[lenMsg - 1] == '\0') {
        DBGPRINTF("dropped NUL at very end of message\n");
        bUpdatedLen = RSTRUE;
        lenMsg--;
    }

    /* then we check if we need to drop trailing LFs, which often make
     * their way into syslog messages unintentionally. In order to remain
     * compatible to recent IETF developments, we allow the user to
     * turn on/off this handling.  rgerhards, 2007-07-23
     */
    if (glbl.GetParserDropTrailingLFOnReception(runConf) && lenMsg > 0 && pszMsg[lenMsg - 1] == '\n') {
        DBGPRINTF("dropped LF at very end of message (DropTrailingLF is set)\n");
        lenMsg--;
        pszMsg[lenMsg] = '\0';
        bUpdatedLen = RSTRUE;
    }

    if (glbl.GetParserDropTrailingCROnReception(runConf) && lenMsg > 0 && pszMsg[lenMsg - 1] == '\r') {
        DBGPRINTF("dropped CR at very end of message (DropTrailingCR is set)\n");
        lenMsg--;
        pszMsg[lenMsg] = '\0';
        bUpdatedLen = RSTRUE;
    }

    /* it is much quicker to sweep over the message and see if it actually
     * needs sanitation than to do the sanitation in any case. So we first do
     * this and terminate when it is not needed - which is expectedly the case
     * for the vast majority of messages. -- rgerhards, 2009-06-15
     * Note that we do NOT check here if tab characters are to be escaped or
     * not. I expect this functionality to be seldomly used and thus I do not
     * like to pay the performance penalty. So the penalty is only with those
     * that actually use it, because we may call the sanitizer without actual
     * need below (but it then still will work perfectly well!). -- rgerhards, 2009-11-27
     */
    int bNeedSanitize = 0;
    iFirstSanitize = lenMsg;
    for (iSrc = 0; iSrc < lenMsg; iSrc++) {
        if (pszMsg[iSrc] < 32) {
            if (glbl.GetParserSpaceLFOnReceive(runConf) && pszMsg[iSrc] == '\n') {
                pszMsg[iSrc] = ' ';
            } else if (pszMsg[iSrc] == '\0' || glbl.GetParserEscapeControlCharactersOnReceive(runConf)) {
                bNeedSanitize = 1;
                if (iFirstSanitize == lenMsg) iFirstSanitize = iSrc;
                if (!glbl.GetParserSpaceLFOnReceive(runConf)) {
                    break;
                }
            }
        } else if (pszMsg[iSrc] > 127 && glbl.GetParserEscape8BitCharactersOnReceive(runConf)) {
            bNeedSanitize = 1;
            if (iFirstSanitize == lenMsg) iFirstSanitize = iSrc;
            if (!glbl.GetParserSpaceLFOnReceive(runConf)) {
                break;
            }
        }
    }

    if (!bNeedSanitize) {
        if (bUpdatedLen == RSTRUE) MsgSetRawMsgSize(pMsg, lenMsg);
        FINALIZE;
    }
    iSrc = iFirstSanitize;

    /* now copy over the message and sanitize it. Note that up to iSrc-1 there was
     * obviously no need to sanitize, so we can go over that quickly...
     */
    iMaxLine = glbl.GetMaxLine(runConf);
    maxDest = lenMsg * 4; /* message can grow at most four-fold */

    if (maxDest > iMaxLine) maxDest = iMaxLine; /* but not more than the max size! */
    if (maxDest < sizeof(szSanBuf))
        pDst = szSanBuf;
    else
        CHKmalloc(pDst = malloc(maxDest + 1));
    if (iSrc > 0) {
        iSrc--; /* go back to where everything is OK */
        if (iSrc > maxDest) {
            DBGPRINTF(
                "parser.Sanitize: have oversize index %zd, "
                "max %zd - corrected, but should not happen\n",
                iSrc, maxDest);
            iSrc = maxDest;
        }
        memcpy(pDst, pszMsg, iSrc); /* fast copy known good */
    }
    iDst = iSrc;
    while (iSrc < lenMsg && iDst < maxDest - 3) { /* leave some space if last char must be escaped */
        if ((pszMsg[iSrc] < 32) && (pszMsg[iSrc] != '\t' || glbl.GetParserEscapeControlCharacterTab(runConf))) {
            if (glbl.GetParserSpaceLFOnReceive(runConf) && pszMsg[iSrc] == '\n') {
                pDst[iDst++] = ' ';
                iSrc++;
                continue;
            }
            /* note: \0 must always be escaped, the rest of the code currently
             * can not handle it! -- rgerhards, 2009-08-26
             */
            if (pszMsg[iSrc] == '\0' || glbl.GetParserEscapeControlCharactersOnReceive(runConf)) {
                /* we are configured to escape control characters. Please note
                 * that this most probably break non-western character sets like
                 * Japanese, Korean or Chinese. rgerhards, 2007-07-17
                 */
                if (glbl.GetParserEscapeControlCharactersCStyle(runConf)) {
                    pDst[iDst++] = '\\';

                    switch (pszMsg[iSrc]) {
                        case '\0':
                            pDst[iDst++] = '0';
                            break;
                        case '\a':
                            pDst[iDst++] = 'a';
                            break;
                        case '\b':
                            pDst[iDst++] = 'b';
                            break;
                        case '\x1b': /* equivalent to '\e' which is not accepted by XLC */
                            pDst[iDst++] = 'e';
                            break;
                        case '\f':
                            pDst[iDst++] = 'f';
                            break;
                        case '\n':
                            pDst[iDst++] = 'n';
                            break;
                        case '\r':
                            pDst[iDst++] = 'r';
                            break;
                        case '\t':
                            pDst[iDst++] = 't';
                            break;
                        case '\v':
                            pDst[iDst++] = 'v';
                            break;
                        default:
                            pDst[iDst++] = 'x';

                            pc = pszMsg[iSrc];
                            pDst[iDst++] = hexdigit[(pc & 0xF0) >> 4];
                            pDst[iDst++] = hexdigit[pc & 0xF];

                            break;
                    }

                } else {
                    pDst[iDst++] = glbl.GetParserControlCharacterEscapePrefix(runConf);
                    pDst[iDst++] = '0' + ((pszMsg[iSrc] & 0300) >> 6);
                    pDst[iDst++] = '0' + ((pszMsg[iSrc] & 0070) >> 3);
                    pDst[iDst++] = '0' + ((pszMsg[iSrc] & 0007));
                }
            }

        } else if (pszMsg[iSrc] > 127 && glbl.GetParserEscape8BitCharactersOnReceive(runConf)) {
            if (glbl.GetParserEscapeControlCharactersCStyle(runConf)) {
                pDst[iDst++] = '\\';
                pDst[iDst++] = 'x';

                pc = pszMsg[iSrc];
                pDst[iDst++] = hexdigit[(pc & 0xF0) >> 4];
                pDst[iDst++] = hexdigit[pc & 0xF];

            } else {
                /* In this case, we also do the conversion. Note that this most
                 * probably breaks European languages. -- rgerhards, 2010-01-27
                 */
                pDst[iDst++] = glbl.GetParserControlCharacterEscapePrefix(runConf);
                pDst[iDst++] = '0' + ((pszMsg[iSrc] & 0300) >> 6);
                pDst[iDst++] = '0' + ((pszMsg[iSrc] & 0070) >> 3);
                pDst[iDst++] = '0' + ((pszMsg[iSrc] & 0007));
            }
        } else {
            pDst[iDst++] = pszMsg[iSrc];
        }
        ++iSrc;
    }
    pDst[iDst] = '\0';

    MsgSetRawMsg(pMsg, (char *)pDst, iDst); /* save sanitized string */

    if (pDst != szSanBuf) free(pDst);

finalize_it:
    RETiRet;
}

/* Helper to compute the offset immediately after the initial PRI.
 * Returns the offset of the first byte after the closing '>' if a valid
 * PRI is found, or -1 if the message does not start with a valid PRI.
 * Valid PRI format is '<' followed by 1 to 3 decimal digits and '>'.
 * The PRI value must also be <= LOG_MAXPRI (191).
 */
static int compute_off_after_pri(const uchar *buf, size_t len, int *pri) {
    if (len < 3 || buf[0] != '<') {
        return -1;
    }
    if (isdigit(buf[1]) && buf[2] == '>') {
        if (pri != NULL) {
            *pri = buf[1] - '0';
        }
        return 3;
    }
    if (len >= 4 && isdigit(buf[1]) && isdigit(buf[2]) && buf[3] == '>') {
        if (pri != NULL) {
            *pri = (buf[1] - '0') * 10 + (buf[2] - '0');
        }
        return 4;
    }
    if (len >= 5 && isdigit(buf[1]) && isdigit(buf[2]) && isdigit(buf[3]) && buf[4] == '>') {
        int val = (buf[1] - '0') * 100 + (buf[2] - '0') * 10 + (buf[3] - '0');
        if (val <= LOG_MAXPRI) {
            if (pri != NULL) {
                *pri = val;
            }
            return 5;
        }
    }
    return -1;
}

/* Return the priority encoded in an uncompressed raw message and the offset
 * after it. This is shared by the full parser and the read-only queue discard
 * check so malformed, absent, and out-of-range PRI values have one definition.
 */
static syslog_pri_t parsePRIFromRaw(const uchar *rawMsg, size_t lenRawMsg, int *pAfterPRIOffs) {
    syslog_pri_t pri = DEFUPRI;
    int offs = 0;

    if (lenRawMsg > 0 && rawMsg[0] == '<') {
        int parsed_pri = 0;
        offs = compute_off_after_pri(rawMsg, lenRawMsg, &parsed_pri);
        if (offs != -1) {
            pri = parsed_pri;
        } else {
            pri = LOG_PRI_INVLD;
            offs = 0;
        }
    }

    if (pAfterPRIOffs != NULL) *pAfterPRIOffs = offs;
    return pri;
}

/* Get the severity available from an ordinary uncompressed raw PRI without
 * changing the message. This is used before the normal parser chain runs when
 * a queue considers discarding a raw message.
 */
int parserGetSeverityForDiscard(smsg_t *pMsg) {
    parserList_t *pParserList;
    const parserList_t *pParserEntry;
    const uchar *rawMsg;
    size_t lenRawMsg;
    syslog_pri_t pri;
    int severity = pMsg->iSeverity;

    if (!(pMsg->msgFlags & NEEDS_PARSING) || (pMsg->msgFlags & NO_PRI_IN_RAW) || pMsg->iLenRawMsg <= 0) {
        return severity;
    }

    /* Only infer PRI when the first parser would do so before invoking the
     * parser chain. The chain is checked below because a plugin can replace
     * that PRI later, and its resulting severity cannot be predicted here.
     */
    pParserList = ruleset.GetParserList(runConf, pMsg);
    if (pParserList == NULL) pParserList = runConf->parsers.pDfltParsLst;
    if (pParserList == NULL || !pParserList->pParser->bDoSanitazion || !pParserList->pParser->bDoPRIParsing) {
        return severity;
    }
    /* These feature flags only ask the core to parse PRI before invoking the
     * parser. Other parser plugins can replace it later (for example pmnull),
     * so only infer severity for the built-in parsers that preserve it.
     */
    for (pParserEntry = pParserList; pParserEntry != NULL; pParserEntry = pParserEntry->pNext) {
        const modInfo_t *const pModule = pParserEntry->pParser->pModule;
        if (pModule == NULL || pModule->pszName == NULL ||
            (strcmp((const char *)pModule->pszName, "builtin:pmrfc5424") &&
             strcmp((const char *)pModule->pszName, "builtin:pmrfc3164"))) {
            return severity;
        }
    }

    rawMsg = pMsg->pszRawMsg;
    lenRawMsg = pMsg->iLenRawMsg;
    if (lenRawMsg > 0 && rawMsg[0] == 'z' && runConf->globals.bSupportCompressionExtension &&
        !(pMsg->msgFlags & NO_LEGACY_Z_DECOMPRESS)) {
        /* Decompression is deliberately deferred to ParseMsg, after queue
         * admission, so attacker-controlled zlib work never runs under the
         * queue mutex. Keep the pre-parse severity for this compressed input.
         */
        return severity;
    }

    pri = parsePRIFromRaw(rawMsg, lenRawMsg, NULL);
    return pri2sev(pri);
}

/* A standard parser to parse out the PRI. This is made available in
 * this module as it is expected that allmost all parsers will need
 * that functionality and so they do not need to implement it themsleves.
 */
rsRetVal parserParsePRI(smsg_t *pMsg) {
    syslog_pri_t pri;
    int afterPRIOffs;
    DEFiRet;

    /* pull PRI */
    pri = DEFUPRI;
    if (pMsg->msgFlags & NO_PRI_IN_RAW) {
        /* In this case, simply do so as if the pri would be right at top */
        msgSetPRI(pMsg, pri);
        MsgSetAfterPRIOffs(pMsg, 0);
    } else {
        pri = parsePRIFromRaw(pMsg->pszRawMsg, pMsg->iLenRawMsg, &afterPRIOffs);
        msgSetPRI(pMsg, pri);
        MsgSetAfterPRIOffs(pMsg, afterPRIOffs);
    }
    RETiRet;
}


/* Parse a received message. The object's rawmsg property is taken and
 * parsed according to the relevant standards. This can later be
 * extended to support configured parsers.
 * rgerhards, 2008-10-09
 */
static rsRetVal ParseMsg(smsg_t *pMsg) {
    rsRetVal localRet = RS_RET_ERR;
    parserList_t *pParserList;
    parser_t *pParser;
    sbool bIsSanitized;
    sbool bPRIisParsed;
    static int iErrMsgRateLimiter = 0;
    DEFiRet;

    if (pMsg->iLenRawMsg == 0) ABORT_FINALIZE(RS_RET_EMPTY_MSG);

    CHKiRet(uncompressMessage(pMsg));

    /* we take the risk to print a non-sanitized string, because this is the best we can get
     * (and that functionality is too important for debugging to drop it...).
     */
    DBGPRINTF("msg parser: flags %x, from '%s', msg '%.60s'\n", pMsg->msgFlags,
              (pMsg->msgFlags & NEEDS_DNSRESOL) ? UCHAR_CONSTANT("~NOTRESOLVED~") : getRcvFrom(pMsg), pMsg->pszRawMsg);

    /* we now need to go through our list of parsers and see which one is capable of
     * parsing the message. Note that the first parser that requires message sanitization
     * will cause it to happen. After that, access to the unsanitized message is no
     * loger possible.
     */
    pParserList = ruleset.GetParserList(runConf, pMsg);
    if (pParserList == NULL) {
        pParserList = runConf->parsers.pDfltParsLst;
    }
    DBGPRINTF("parse using parser list %p%s.\n", pParserList,
              (pParserList == runConf->parsers.pDfltParsLst) ? " (the default list)" : "");

    bIsSanitized = RSFALSE;
    bPRIisParsed = RSFALSE;
    while (pParserList != NULL) {
        pParser = pParserList->pParser;
        if (pParser->bDoSanitazion && bIsSanitized == RSFALSE) {
            CHKiRet(SanitizeMsg(pMsg));
            if (pParser->bDoPRIParsing && bPRIisParsed == RSFALSE) {
                CHKiRet(parserParsePRI(pMsg));
                bPRIisParsed = RSTRUE;
            }
            bIsSanitized = RSTRUE;
        }
        if (pParser->pModule->mod.pm.parse2 == NULL)
            localRet = pParser->pModule->mod.pm.parse(pMsg);
        else
            localRet = pParser->pModule->mod.pm.parse2(pParser->pInst, pMsg);
        DBGPRINTF("Parser '%s' returned %d\n", pParser->pName, localRet);
        if (localRet != RS_RET_COULD_NOT_PARSE) break;
        pParserList = pParserList->pNext;
    }

    /* We need to log a warning message and drop the message if we did not find a parser.
     * Note that we log at most the first 1000 message, as this may very well be a problem
     * that causes a message generation loop. We do not synchronize that counter, it doesn't
     * matter if we log a handful messages more than we should...
     */
    if (localRet != RS_RET_OK) {
        if (++iErrMsgRateLimiter < 1000) {
            LogError(0, localRet,
                     "Error: one message could not be processed by "
                     "any parser, message is being discarded (start of raw msg: '%.60s')",
                     pMsg->pszRawMsg);
        }
        DBGPRINTF("No parser could process the message (state %d), we need to discard it.\n", localRet);
        ABORT_FINALIZE(localRet);
    }

    /* A parser that accepts a message must leave a valid MSG offset. Some
     * (e.g. pmdb2diag before it was fixed, or out-of-tree parsers) did not,
     * which left offMSG at its "not set" value. Default the MSG part to the
     * text after PRI so that all consumers see a consistent message.
     */
    if (pMsg->offMSG < 0) {
        DBGPRINTF(
            "parser '%s' accepted the message without setting the MSG offset, "
            "using the offset after PRI\n",
            pParser->pName);
        MsgSetMSGoffs(pMsg, pMsg->offAfterPRI);
    }

    /* "finalize" message object */
    pMsg->msgFlags &= ~NEEDS_PARSING; /* this message is now parsed */

finalize_it:
    RETiRet;
}

/* This destroys the master parserlist and all of its parser entries.
 * Parser modules are NOT unloaded, rsyslog does that at a later stage
 * for all dynamically loaded modules.
 */
static rsRetVal destroyMasterParserList(parserList_t *pParserListRoot) {
    DEFiRet;
    parserList_t *pParsLst;
    parserList_t *pParsLstDel;

    pParsLst = pParserListRoot;
    while (pParsLst != NULL) {
        parserDestruct(&pParsLst->pParser);
        pParsLstDel = pParsLst;
        pParsLst = pParsLst->pNext;
        free(pParsLstDel);
    }
    RETiRet;
}

/* queryInterface function-- rgerhards, 2009-11-03
 */
BEGINobjQueryInterface(parser)
    CODESTARTobjQueryInterface(parser);
    if (pIf->ifVersion != parserCURR_IF_VERSION) { /* check for current version, increment on each change */
        ABORT_FINALIZE(RS_RET_INTERFACE_NOT_SUPPORTED);
    }

    /* ok, we have the right interface, so let's fill it
     * Please note that we may also do some backwards-compatibility
     * work here (if we can support an older interface version - that,
     * of course, also affects the "if" above).
     */
    pIf->Construct = parserConstruct;
    pIf->ConstructFinalize = parserConstructFinalize;
    pIf->Destruct = parserDestruct;
    pIf->SetName = SetName;
    pIf->SetModPtr = SetModPtr;
    pIf->SetDoPRIParsing = SetDoPRIParsing;
    pIf->ParseMsg = ParseMsg;
    pIf->SanitizeMsg = SanitizeMsg;
    pIf->DestructParserList = DestructParserList;
    pIf->AddParserToList = AddParserToList;
    pIf->AddDfltParser = AddDfltParser;
    pIf->FindParser = FindParser;
    pIf->destroyMasterParserList = destroyMasterParserList;
finalize_it:
ENDobjQueryInterface(parser)

/* Exit our class.
 * rgerhards, 2009-11-04
 */
BEGINObjClassExit(parser, OBJ_IS_CORE_MODULE) /* class, version */
    objRelease(glbl, CORE_COMPONENT);
    objRelease(datetime, CORE_COMPONENT);
    objRelease(ruleset, CORE_COMPONENT);
ENDObjClassExit(parser)


/* Initialize the parser class. Must be called as the very first method
 * before anything else is called inside this class.
 * rgerhards, 2009-11-02
 */
BEGINObjClassInit(parser, 1, OBJ_IS_CORE_MODULE) /* class, version */
    /* request objects we use */
    CHKiRet(objUse(glbl, CORE_COMPONENT));
    CHKiRet(objUse(datetime, CORE_COMPONENT));
    CHKiRet(objUse(ruleset, CORE_COMPONENT));
ENDObjClassInit(parser)
