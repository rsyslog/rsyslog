/* SPDX-License-Identifier: Apache-2.0 */
/* msg.h
 * Header file for all msg-related functions.
 *
 * File begun on 2007-07-13 by RGerhards (extracted from syslogd.c)
 *
 * Copyright 2007-2025 Rainer Gerhards and Adiscon GmbH.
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
#include "template.h" /* this is a quirk, but these two are too interdependant... */

#ifndef MSG_H_INCLUDED
    #define MSG_H_INCLUDED 1

    #include <pthread.h>
    #include <libestr.h>
    #include <stdint.h>
    #include <json.h>
    #include "obj.h"
    #include "syslogd-types.h"
    #include "template.h"
    #include "atomic.h"

/* rgerhards 2004-11-08: The following structure represents a
 * syslog message.
 *
 * Important Note:
 * The message object is used for multiple purposes (once it
 * has been created). Once created, it actully is a read-only
 * object (though we do not specifically express this). In order
 * to avoid multiple copies of the same object, we use a
 * reference counter. This counter is set to 1 by the constructer
 * and increased by 1 with a call to MsgAddRef(). The destructor
 * checks the reference count. If it is more than 1, only the counter
 * will be decremented. If it is 1, however, the object is actually
 * destroyed. To make this work, it is vital that MsgAddRef() is
 * called each time a "copy" is stored somewhere.
 *
 * WARNING: this structure is not calloc()ed, so be careful when
 * adding new fields. You need to initialize them in
 * msgBaseConstruct(). That function header comment also describes
 * why this is the case.
 */
struct msg {
    BEGINobjInstance
        ; /* Data to implement generic object - MUST be the first data element! */
        flowControl_t flowCtlType;
        /**< type of flow control we can apply, for enqueueing, needs not to be persisted because
                            once data has entered the queue, this property is no longer needed. */
        pthread_mutex_t mut;
        int iRefCount; /* number of holders of this message; 0 = unused */
        sbool bParseSuccess; /* set to reflect state of last executed higher level parser */
        unsigned short iSeverity; /* the severity  */
        unsigned short iFacility; /* Facility code */
        int offAfterPRI; /* offset, at which raw message WITHOUT PRI part starts in pszRawMsg */
        int offMSG; /* offset at which the MSG part starts in pszRawMsg */
        short iProtocolVersion; /* protocol version of message received 0 - legacy, 1 syslog-protocol) */
        int msgFlags; /* flags associated with this message */
        int iLenRawMsg; /* length of raw message */
        int iLenMSG; /* Length of the MSG part */
        int iLenTAG; /* Length of the TAG part */
        int iLenHOSTNAME; /* Length of HOSTNAME */
        int iLenPROGNAME; /* Length of PROGNAME (-1 = not yet set) */
        uchar *pszRawMsg; /* message as it was received on the wire. This is important in case we
                           * need to preserve cryptographic verifiers.  */
        uchar *pszHOSTNAME; /* HOSTNAME from syslog message */
        char *pszRcvdAt3164; /* cached reception time, RFC 3164 text (15 chars) */
        char *pszRcvdAt3339; /* cached reception time, RFC 3339 text (up to 32 chars) */
        char *pszRcvdAt_MySQL; /* cached reception time, MySQL text (14 chars) */
        char *pszRcvdAt_PgSQL; /* cached reception time, PgSQL text (21 chars) */
        char *pszTIMESTAMP3164; /* cached TIMESTAMP, RFC 3164 text (15 chars) */
        char *pszTIMESTAMP3339; /* cached TIMESTAMP, RFC 3339 text (up to 32 chars) */
        char *pszTIMESTAMP_MySQL; /* cached TIMESTAMP, MySQL text (14 chars) */
        char *pszTIMESTAMP_PgSQL; /* cached TIMESTAMP, PgSQL text (21 chars) */
        uchar *pszStrucData; /* STRUCTURED-DATA */
        rs_size_t lenStrucData; /* (cached) length of STRUCTURED-DATA */
        cstr_t *pCSAPPNAME; /* APP-NAME */
        cstr_t *pCSPROCID; /* PROCID */
        cstr_t *pCSMSGID; /* MSGID */
        prop_t *pInputName; /* input name property */
        prop_t *pRcvFromIP; /* IP of system message was received from */
        prop_t *pRcvFromPort; /* port of system message was received from */
        union {
            prop_t *pRcvFrom; /* name of system message was received from */
            struct sockaddr_storage *pfrominet; /* unresolved name */
        } rcvFrom;

        ruleset_t *pRuleset; /* ruleset to be used for processing this message */
        time_t ttGenTime; /* time msg object was generated, same as tRcvdAt, but a Unix timestamp.
                     While this field looks redundant, it is required because a Unix timestamp
                     is used at later processing stages (namely in the output arena). Thanks to
                     the subleties of how time is defined, there is no reliable way to reconstruct
                     the Unix timestamp from the syslogTime fields (in practice, we may be close
                     enough to reliable, but I prefer to leave the subtle things to the OS, where
                     it obviously is solved in way or another...). */
        struct syslogTime tRcvdAt; /* time the message entered this program */
        struct syslogTime tTIMESTAMP; /* (parsed) value of the timestamp */
        struct json_object *json;
        struct json_object *localvars;
    #ifdef HAVE_LOGNORM_TURBO
        /* Opaque turbo result slot, set by the mmnormalize turbo path.
         * Enables zero-JSON data flow: template resolution reads fields
         * directly from the snapshot without building a json-c tree.
         * No liblognorm dependency: uses void* + function pointer callbacks.
         * Attach, overwrite, release, and every read from a message that
         * another thread holds happen under mut (see msg.c, Concurrency &
         * Locking). */
        void *turbo_result;
        void (*turbo_result_free)(void *);
        void (*turbo_result_to_json)(void *, struct json_object **);
        int (*turbo_result_get_str)(void *, const uchar *, int, const uchar **, rs_size_t *);
        /* Shared-ownership refcount for turbo_result across MsgDup() copies.
         * NULL while a single message owns the snapshot (the common case:
         * no allocation, no atomics); lazily allocated on the first dup.
         * The last owner (counter reaches 0) frees the snapshot. */
        unsigned *turbo_result_refs;
        /* Set under pMsg->mut once turbo fields have been merged into
         * pMsg->json, which then serves every $! read: get_str is only
         * consulted while pMsg->json is NULL. Materialize is idempotent and
         * keeps the turbo callbacks; a snapshot attached later is merged
         * into the tree on the next access. */
        sbool turbo_json_ready;
    #endif
        /* some fixed-size buffers to save malloc()/free() for frequently used fields (from the default templates) */
        uchar szRawMsg[CONF_RAWMSG_BUFSIZE];
        /* most messages are small, and these are stored here (without malloc/free!) */
        uchar szHOSTNAME[CONF_HOSTNAME_BUFSIZE];
        union {
            uchar *ptr; /* pointer to progname value */
            uchar szBuf[CONF_PROGNAME_BUFSIZE];
        } PROGNAME;
        union {
            uchar *pszTAG; /* pointer to tag value */
            uchar szBuf[CONF_TAG_BUFSIZE];
        } TAG;
        char pszTimestamp3164[CONST_LEN_TIMESTAMP_3164 + 1];
        char pszTimestamp3339[CONST_LEN_TIMESTAMP_3339 + 1];
        char pszTIMESTAMP_SecFrac[7];
        /* Note: a pointer is 64 bits/8 char, so this is actually fewer than a pointer! */
        char pszRcvdAt_SecFrac[7];
        /* same as above. Both are fractional seconds for their respective timestamp */
        char pszTIMESTAMP_Unix[12]; /* almost as small as a pointer! */
        char pszRcvdAt_Unix[12];
        char dfltTZ[8]; /* 7 chars max, less overhead than ptr! */
        uchar *pszUUID; /* uuid property; created on first use (32 hex digits), kept as is when deserialized */
};


    /* message flags (msgFlags), not an enum for historical reasons */
    #define NOFLAG 0x000
    /* no flag is set (to be used when a flag must be specified and none is required) */
    #define INTERNAL_MSG 0x001
    /* msg generated by logmsgInternal() --> special handling */
    /* 0x002 not used because it was previously a known value - rgerhards, 2008-10-09 */
    #define IGNDATE 0x004
    /* ignore, if given, date in message and use date of reception as msg date */
    #define MARK 0x008
    /* this message is a mark */
    #define NEEDS_PARSING 0x010
    /* raw message, must be parsed before processing can be done */
    #define PARSE_HOSTNAME 0x020
    /* parse the hostname during message parsing */
    #define NEEDS_DNSRESOL 0x040
    /* fromhost address is unresolved and must be locked up via DNS reverse lookup first */
    #define NEEDS_ACLCHK_U 0x080
    /* check UDP ACLs after DNS resolution has been done in main queue consumer */
    #define NO_PRI_IN_RAW 0x100
    /* rawmsg does not include a PRI (Solaris!), but PRI is already set correctly in the msg object */
    #define PRESERVE_CASE 0x200
    /* fromhost keeps the case of the resolved name (input preservecase option) */
    #define NO_LEGACY_Z_DECOMPRESS 0x400
    /* skip built-in legacy 'z' transport-frame decompression */

    /* (syslog) protocol types */
    #define MSG_LEGACY_PROTOCOL 0
    #define MSG_RFC5424_PROTOCOL 1

    #define MAX_VARIABLE_NAME_LEN 1024

/* function prototypes
 */
PROTOTYPEObjClassInit(msg);
rsRetVal msgConstruct(smsg_t **ppThis);
rsRetVal msgConstructWithTime(smsg_t **ppThis, const struct syslogTime *stTime, const time_t ttGenTime);
rsRetVal msgConstructForDeserializer(smsg_t **ppThis);
rsRetVal msgConstructFinalizer(smsg_t *pThis);
rsRetVal msgDestruct(smsg_t **ppM);
smsg_t *MsgDup(smsg_t *pOld);
    #ifdef HAVE_LOGNORM_TURBO
/**
 * @brief Release a message's reference to its turbo parse snapshot.
 *
 * The snapshot can be shared across MsgDup() copies. This function decrements
 * the shared ownership count, frees the snapshot for the last owner, and
 * clears the message's snapshot pointer, callbacks, and turbo_json_ready
 * flag. Callers must hold @p pMsg's mutex or otherwise have exclusive access
 * to the message (msgDestruct of the last iRefCount owner qualifies).
 * Never invoke turbo_result_free directly.
 *
 * @param pMsg Message whose turbo snapshot reference is released.
 */
void MsgReleaseTurboResult(smsg_t *pMsg);
/**
 * @brief Project the turbo snapshot into pMsg->json.
 *
 * For callers that persist the JSON tree (queue codecs): the snapshot is an
 * opaque module-owned blob and cannot cross a queue file. Idempotent.
 *
 * This function acquires and releases @p pMsg's mutex itself, unlike
 * MsgReleaseTurboResult() above, which requires the caller to hold it. The
 * mutex is not recursive, so a caller already holding it must not call this.
 *
 * @return RS_RET_OK, or RS_RET_OUT_OF_MEMORY when the tree could not be built.
 */
rsRetVal MsgTurboMaterialize(smsg_t *pMsg);
    #endif
smsg_t *MsgAddRef(smsg_t *pM);
void setProtocolVersion(smsg_t *pM, int iNewVersion);
/** Set a message's input-name property.
 * @param pMsg message to update
 * @param inputName property retained by the message; the caller remains
 * responsible for releasing its own reference
 */
void MsgSetInputName(smsg_t *pMsg, prop_t *inputName);
rsRetVal MsgSetInputNameStr(smsg_t *pMsg, const uchar *text, int len);
rsRetVal MsgSetRcvFromText(smsg_t *pMsg, const uchar *text, int len);
rsRetVal MsgSetRcvFromIPText(smsg_t *pMsg, const uchar *text, int len);
rsRetVal MsgSetRcvFromPortText(smsg_t *pMsg, const uchar *text, int len);
void MsgSetDfltTZ(smsg_t *pThis, char *tz);
rsRetVal MsgSetAPPNAME(smsg_t *pMsg, const char *pszAPPNAME);
rsRetVal MsgSetPROCID(smsg_t *pMsg, const char *pszPROCID);
rsRetVal MsgSetMSGID(smsg_t *pMsg, const char *pszMSGID);
void MsgSetParseSuccess(smsg_t *pMsg, int bSuccess);
void MsgSetTAG(smsg_t *pMsg, const uchar *pszBuf, const size_t lenBuf);
void MsgSetRuleset(smsg_t *pMsg, ruleset_t *);
rsRetVal MsgSetRulesetByName(smsg_t *pMsg, cstr_t *rulesetName);
rsRetVal MsgSetFlowControlType(smsg_t *pMsg, flowControl_t eFlowCtl);
rsRetVal MsgSetStructuredData(smsg_t *const pMsg, const char *pszStrucData);
rsRetVal MsgAddToStructuredData(smsg_t *pMsg, uchar *toadd, rs_size_t len);
void MsgGetStructuredData(smsg_t *pM, uchar **pBuf, rs_size_t *len);
rsRetVal msgSetFromSockinfo(smsg_t *pThis, struct sockaddr_storage *sa);
rsRetVal msgSetFromSockinfoLen(smsg_t *pThis, const struct sockaddr_storage *sa, size_t salen);
/** Set a message's received-from property.
 * @param pMsg message to update
 * @param rcvFrom property retained by the message; the caller remains
 * responsible for releasing its own reference
 */
void MsgSetRcvFrom(smsg_t *pMsg, prop_t *rcvFrom);
void MsgSetRcvFromStr(smsg_t *const pMsg, const uchar *pszRcvFrom, const int, prop_t **);
rsRetVal MsgSetRcvFromIP(smsg_t *pMsg, prop_t *);
rsRetVal MsgSetRcvFromIPStr(smsg_t *const pThis, const uchar *psz, const int len, prop_t **ppProp);
rsRetVal MsgSetRcvFromPort(smsg_t *pMsg, prop_t *);
rsRetVal MsgSetRcvFromPortStr(smsg_t *const pThis, const uchar *psz, const int len, prop_t **ppProp);
void MsgSetHOSTNAME(smsg_t *pMsg, const uchar *pszHOSTNAME, const int lenHOSTNAME);
rsRetVal MsgSetAfterPRIOffs(smsg_t *pMsg, int offs);
void MsgSetMSGoffs(smsg_t *pMsg, int offs);
void MsgSetRawMsgWOSize(smsg_t *pMsg, char *pszRawMsg);
void ATTR_NONNULL() MsgSetRawMsg(smsg_t *const pThis, const char *const pszRawMsg, const size_t lenMsg);
rsRetVal MsgReplaceMSG(smsg_t *pThis, const uchar *pszMSG, int lenMSG);
uchar *MsgGetProp(smsg_t *pMsg,
                  struct templateEntry *pTpe,
                  msgPropDescr_t *pProp,
                  rs_size_t *pPropLen,
                  unsigned short *pbMustBeFreed,
                  struct syslogTime *ttNow);
void getTAG(smsg_t *pM, uchar **ppBuf, int *piLen, sbool);
const char *getTimeReported(smsg_t *pM, enum tplFormatTypes eFmt);
const char *getPRI(smsg_t *pMsg);
int getPRIi(const smsg_t *const pM);
int ATTR_NONNULL() getRawMsgLen(const smsg_t *const pMsg);
void getRawMsg(const smsg_t *pM, uchar **pBuf, int *piLen);
void ATTR_NONNULL() MsgTruncateToMaxSize(smsg_t *const pThis);
rsRetVal msgAddJSON(smsg_t *pM, uchar *name, struct json_object *json, int force_reset, int sharedReference);
rsRetVal msgAddMetadata(smsg_t *msg, uchar *metaname, uchar *metaval);
rsRetVal msgAddMultiMetadata(smsg_t *msg, const uchar **metaname, const uchar **metaval, const int count);
rsRetVal MsgGetSeverity(smsg_t *pThis, int *piSeverity);
rsRetVal MsgDeserialize(smsg_t *pMsg, strm_t *pStrm);
struct json_object *msgParseSerializedJSON(const char *str, int len);
rsRetVal MsgSetPropsViaJSON(smsg_t *__restrict__ const pMsg, const uchar *__restrict__ const json);
rsRetVal MsgSetPropsViaJSON_Object(smsg_t *__restrict__ const pMsg, struct json_object *json);
/* returns a newly allocated string the caller must free, or NULL on
 * out of memory (including a failed turbo $! materialization) */
const uchar *msgGetJSONMESG(smsg_t *__restrict__ const pMsg);

/* Lock and unlock the per-message mutex, which guards the lazily
 * filled fields (cached time texts, program name, uuid, JSON trees).
 * Calls must be paired; the mutex is not recursive.
 */
void MsgLock(smsg_t *pMsg);
void MsgUnlock(smsg_t *pMsg);

uchar *getMSG(smsg_t *pM);
const char *getHOSTNAME(smsg_t *pM);
char *getPROCID(smsg_t *pM, sbool bLockMutex);
char *getAPPNAME(smsg_t *pM, sbool bLockMutex);
void setMSGLen(smsg_t *pM, int lenMsg);
int getMSGLen(smsg_t *pM);
void getInputName(const smsg_t *const pM, uchar **ppsz, int *const plen);

int getHOSTNAMELen(smsg_t *pM);
uchar *getProgramName(smsg_t *pM, sbool bLockMutex);
uchar *getRcvFrom(smsg_t *pM);
uchar *getRcvFromIP(smsg_t *pM);
uchar *getRcvFromPort(smsg_t *pM);
void MsgGetRcvFromProp(smsg_t *pM, propid_t propid, uchar **ppsz, int *plen);
rsRetVal propNameToID(const uchar *pName, propid_t *pPropID);
uchar *propIDToName(propid_t propID);
rsRetVal ATTR_NONNULL() msgCheckVarExists(smsg_t *const pMsg, msgPropDescr_t *pProp);
rsRetVal msgGetJSONPropJSON(smsg_t *pMsg, msgPropDescr_t *pProp, struct json_object **pjson);
rsRetVal msgGetJSONPropJSONorString(smsg_t *const pMsg,
                                    msgPropDescr_t *pProp,
                                    struct json_object **pjson,
                                    uchar **pcstr);
rsRetVal msgGetJSONPropSVar(smsg_t *const pMsg, msgPropDescr_t *pProp, struct svar *out);
rsRetVal msgRewriteJSON(smsg_t *const pMsg,
                        msgPropDescr_t *const pProp,
                        rsRetVal (*const rewrite)(struct json_object *, struct json_object **, void *),
                        void *const ctx);
rsRetVal getJSONPropVal(
    smsg_t *pMsg, msgPropDescr_t *pProp, uchar **pRes, rs_size_t *buflen, unsigned short *pbMustBeFreed);
rsRetVal msgSetJSONFromVar(smsg_t *pMsg, uchar *varname, struct svar *var, int force_reset);
rsRetVal msgDelJSON(smsg_t *pMsg, uchar *varname);
rsRetVal jsonFind(smsg_t *const pMsg, msgPropDescr_t *pProp, struct json_object **jsonres);
struct json_object *jsonDeepCopy(struct json_object *src);
struct json_object *jsonNewDouble(double d);

rsRetVal msgPropDescrFill(msgPropDescr_t *pProp, uchar *name, int nameLen);
void msgPropDescrDestruct(msgPropDescr_t *pProp);
void msgSetPRI(smsg_t *const __restrict__ pMsg, syslog_pri_t pri);

    #define msgGetProtocolVersion(pM) ((pM)->iProtocolVersion)

    /* returns non-zero if the message has structured data, 0 otherwise */
    #define MsgHasStructuredData(pM) (((pM)->pszStrucData == NULL) ? 0 : 1)

/* ------------------------------ some inline functions ------------------------------ */

/* add Metadata to the message. This is stored in a special JSON
 * container. Note that only string types are currently supported,
 * what should pose absolutely no problem with the string-ish nature
 * of rsyslog metadata.
 * added 2015-01-09 rgerhards
 */
/* set raw message size. This is needed in some cases where a trunctation is necessary
 * but the raw message must not be newly set. The most important (and currently only)
 * use case is if we remove trailing LF or NUL characters. Note that the size can NOT
 * be extended, only shrunk!
 * rgerhards, 2009-08-26
 */
static inline void __attribute__((unused)) MsgSetRawMsgSize(smsg_t *const __restrict__ pMsg, const size_t newLen) {
    assert(newLen <= (size_t)pMsg->iLenRawMsg);
    pMsg->iLenRawMsg = newLen;
    pMsg->pszRawMsg[newLen] = '\0';
}

    /* get the ruleset that is associated with the ruleset.
     * May be NULL. -- rgerhards, 2009-10-27
     */
    #define MsgGetRuleset(pMsg) ((pMsg)->pRuleset)

#endif /* #ifndef MSG_H_INCLUDED */
