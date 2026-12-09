/* SPDX-License-Identifier: Apache-2.0 */

/* pmrelayed.c
 *
 * Restores the data that a relay sends in a JSON header in front of each
 * message, for instance with omfwd:
 *
 *   {"fromhost-ip":"192.0.2.19","fromhost-port":51328,"fromhost":"host1",
 *    "timegenerated":"2026-12-08T17:00:00.123456+01:00",
 *    "!site":"paris",".relay":{"hop":1}}<original raw message>
 *
 * Like pmaixforwardedfrom, this parser does not parse the message. It reads
 * the JSON object at the start of the raw message, applies the keys it knows
 * to the message, strips the object from the raw message and returns
 * RS_RET_COULD_NOT_PARSE, so that the next parsers of the chain see the
 * original message, which starts right after the closing brace. Every key is
 * optional, so {} is a valid header, and unknown keys and invalid values are
 * ignored. A message that does not start with a JSON object is passed on
 * unchanged.
 *
 * The "prefix" parameter sets a fixed text that must come before the object,
 * as a protocol marker. A message that does not start with it is passed on
 * unchanged at once, and the prefix is stripped with the object.
 *
 * It must come first in the parser chain. It asks for neither sanitization
 * nor PRI parsing, so that the core does both right before the next parser,
 * on the message without the header.
 *
 * Concurrency & Locking: the parser keeps no state of its own. It only changes
 * the message it is given, which belongs to the calling thread while it is
 * parsed, and the prefix of an instance is only read once the configuration
 * is loaded, so it needs no lock.
 *
 * Copyright 2026 Julien Thomas @ ZENETYS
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
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <net/if.h>
#include <json.h>
#include "conf.h"
#include "syslogd-types.h"
#include "template.h"
#include "msg.h"
#include "module-template.h"
#include "glbl.h"
#include "errmsg.h"
#include "parser.h"
#include "datetime.h"
#include "unicode-helper.h"
#include "rsconf.h"

MODULE_TYPE_PARSER
MODULE_TYPE_NOKEEP;
PARSER_NAME("rsyslog.relayed")
MODULE_CNFNAME("pmrelayed")

DEF_PMOD_STATIC_DATA;
DEFobjCurrIf(glbl) DEFobjCurrIf(parser) DEFobjCurrIf(datetime)


    /* parser instance parameters */
    static struct cnfparamdescr parserpdescr[] = {{"prefix", eCmdHdlrString, 0}};
static struct cnfparamblk parserpblk = {CNFPARAMBLK_VERSION, sizeof(parserpdescr) / sizeof(struct cnfparamdescr),
                                        parserpdescr};

struct instanceConf_s {
    char *prefix; /* text before the header, or NULL */
    size_t len_prefix;
};


/* Neither sanitization nor PRI parsing: the PRI must be read after the header
 * is removed.
 */
BEGINisCompatibleWithFeature
    CODESTARTisCompatibleWithFeature;
ENDisCompatibleWithFeature


BEGINfreeParserInst
    CODESTARTfreeParserInst;
    if (pInst != NULL) free(pInst->prefix);
ENDfreeParserInst


BEGINcheckParserInst
    CODESTARTcheckParserInst;
ENDcheckParserInst


BEGINnewParserInst
    struct cnfparamvals *pvals = NULL;
    int i;
    CODESTARTnewParserInst;
    CHKmalloc(inst = calloc(1, sizeof(instanceConf_t)));
    if (lst == NULL) FINALIZE; /* default instance, no parameters */

    if ((pvals = nvlstGetParams(lst, &parserpblk, NULL)) == NULL) ABORT_FINALIZE(RS_RET_MISSING_CNFPARAMS);
    if (Debug) {
        dbgprintf("parser param blk in pmrelayed:\n");
        cnfparamsPrint(&parserpblk, pvals);
    }
    for (i = 0; i < parserpblk.nParams; ++i) {
        if (!pvals[i].bUsed) continue;
        if (!strcmp(parserpblk.descr[i].name, "prefix")) {
            CHKmalloc(inst->prefix = es_str2cstr(pvals[i].val.d.estr, NULL));
            inst->len_prefix = strlen(inst->prefix);
        } else {
            dbgprintf("pmrelayed: program error, non-handled param '%s'\n", parserpblk.descr[i].name);
        }
    }
finalize_it:
    CODE_STD_FINALIZERnewParserInst if (pvals != NULL) cnfparamvalsDestruct(pvals, &parserpblk);
    if (iRet != RS_RET_OK) freeParserInst(inst);
ENDnewParserInst


/* Header values, checked before the message is changed. */
struct relayed_header {
    const char *fromhost_ip; /* "" to clear it, or NULL */
    const char *fromhost_port; /* "" to clear it, or NULL */
    const char *fromhost; /* "" to clear it, or NULL */
    int has_timegenerated; /* timegenerated is set */
    struct syslogTime timegenerated;
};


/* Returns the text of a JSON string, or NULL for any other value. A JSON
 * string may hold a NUL ("\u0000"), where the C string functions would stop:
 * such a string gives NULL too, so that no value is checked in part only.
 */
static const char *get_string(struct fjson_object *const val) {
    const char *text;

    if (!fjson_object_is_type(val, fjson_type_string)) return NULL;
    text = fjson_object_get_string(val);
    return strlen(text) == (size_t)fjson_object_get_string_len(val) ? text : NULL;
}


/* Parses a whole RFC 3339 date. */
static int parse_timegenerated(const char *const text, struct syslogTime *const ts) {
    uchar *p = (uchar *)text;
    int len = strlen(text);

    return datetime.ParseTIMESTAMP3339(ts, &p, &len) == RS_RET_OK && len == 0;
}


/* Reads a fromhost-port value into *port, as text: a JSON integer, or a
 * decimal string without sign, space or leading zero, from 1 to 65535. Null,
 * an empty string, 0 and "0" give "", which clears the port. Returns 0 for any
 * other value.
 */
static int parse_port(struct fjson_object *const val, const char **const port) {
    if (val == NULL) {
        *port = "";
        return 1;
    }
    if (fjson_object_is_type(val, fjson_type_int)) {
        const int64_t n = fjson_object_get_int64(val);

        if (n < 0 || n > 65535) return 0;
        *port = n == 0 ? "" : fjson_object_get_string(val);
        return 1;
    }
    if (fjson_object_is_type(val, fjson_type_string)) {
        const char *const s = get_string(val);
        const size_t len = s != NULL ? strlen(s) : 0;
        int n = 0;

        if (s == NULL || len > 5 || (len > 1 && s[0] == '0')) return 0;
        for (size_t i = 0; i < len; ++i) {
            if (s[i] < '0' || s[i] > '9') return 0;
            n = n * 10 + (s[i] - '0');
        }
        if (n > 65535) return 0;
        *port = n == 0 ? "" : s; /* "" and "0" clear the port */
        return 1;
    }
    return 0;
}


/* The characters a fromhost value may hold: those of a host name and of an
 * IPv4 or IPv6 address with its zone index. This keeps out spaces, control
 * and binary characters.
 */
static const char fromhost_chars[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-_:%";
#define FROMHOST_MAX_LEN 253 /* the longest DNS name */


/* The characters of an IPv6 zone index, an interface name or number. */
static const char zone_chars[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-_";


/* Tells whether text is an IPv4 or IPv6 address. An IPv6 address may end with
 * a zone index, as rsyslog writes the address of a link-local sender:
 * "fe80::1%eth0". The zone is that of the relay, so only its characters are
 * checked.
 */
static int is_ip_address(const char *const text) {
    unsigned char addr[sizeof(struct in6_addr)];
    char addr_text[INET6_ADDRSTRLEN];
    const char *const zone = strchr(text, '%');
    size_t len_addr;
    size_t len_zone;

    if (zone == NULL) return inet_pton(AF_INET, text, addr) == 1 || inet_pton(AF_INET6, text, addr) == 1;
    len_addr = zone - text;
    len_zone = strlen(zone + 1);
    if (len_addr >= sizeof(addr_text) || len_zone == 0 || len_zone >= IF_NAMESIZE) return 0;
    if (strspn(zone + 1, zone_chars) != len_zone) return 0;
    memcpy(addr_text, text, len_addr);
    addr_text[len_addr] = '\0';
    return inet_pton(AF_INET6, addr_text, addr) == 1;
}


/* Reads the header keys into hdr_vals. Unknown keys and invalid values are
 * simply ignored, with a debug message.
 */
static void read_header(struct fjson_object *const hdr, struct relayed_header *const hdr_vals) {
    struct fjson_object_iterator it = fjson_object_iter_begin(hdr);
    const struct fjson_object_iterator it_end = fjson_object_iter_end(hdr);

    memset(hdr_vals, 0, sizeof(*hdr_vals));
    for (; !fjson_object_iter_equal(&it, &it_end); fjson_object_iter_next(&it)) {
        const char *const key = fjson_object_iter_peek_name(&it);
        struct fjson_object *const val = fjson_object_iter_peek_value(&it);

        if (!strcmp(key, "fromhost-ip")) {
            const char *const ip = get_string(val);

            if (val == NULL || (ip != NULL && ip[0] == '\0')) {
                hdr_vals->fromhost_ip = ""; /* null or "" clears fromhost-ip */
            } else if (ip != NULL && is_ip_address(ip)) {
                hdr_vals->fromhost_ip = ip;
            } else {
                DBGPRINTF("pmrelayed: fromhost-ip is not an IPv4 or IPv6 address, ignored\n");
            }
        } else if (!strcmp(key, "fromhost-port")) {
            if (!parse_port(val, &hdr_vals->fromhost_port))
                DBGPRINTF("pmrelayed: fromhost-port is not a port, ignored\n");
        } else if (!strcmp(key, "fromhost")) {
            const char *const host = get_string(val);
            const size_t host_len = host != NULL ? strlen(host) : 0;

            if (val == NULL) {
                hdr_vals->fromhost = ""; /* null clears fromhost, as "" does */
            } else if (host != NULL && host_len <= FROMHOST_MAX_LEN && strspn(host, fromhost_chars) == host_len) {
                hdr_vals->fromhost = host;
            } else {
                DBGPRINTF("pmrelayed: fromhost is not a host name or address, ignored\n");
            }
        } else if (!strcmp(key, "timegenerated")) {
            const char *const date = get_string(val);

            if (date != NULL && parse_timegenerated(date, &hdr_vals->timegenerated)) {
                hdr_vals->has_timegenerated = 1;
            } else {
                DBGPRINTF("pmrelayed: timegenerated is not an RFC 3339 date, ignored\n");
            }
        } else if (key[0] != '!' && key[0] != '.') {
            DBGPRINTF("pmrelayed: unknown header key '%s' ignored\n", key);
        }
    }
}


/* Sets the message variables of the header keys starting with "!" or ".",
 * with their JSON value as it is, as a reset statement does. A variable that
 * cannot be set is skipped.
 */
static void add_variables(smsg_t *const pMsg, struct fjson_object *const hdr) {
    struct fjson_object_iterator it = fjson_object_iter_begin(hdr);
    const struct fjson_object_iterator it_end = fjson_object_iter_end(hdr);

    for (; !fjson_object_iter_equal(&it, &it_end); fjson_object_iter_next(&it)) {
        const char *const key = fjson_object_iter_peek_name(&it);
        struct fjson_object *const val = fjson_object_iter_peek_value(&it);

        if (key[0] != '!' && key[0] != '.') continue;
        /* msgAddJSON() takes over a reference, and drops it on error */
        if (msgAddJSON(pMsg, (uchar *)key, fjson_object_get(val), 1, 0) != RS_RET_OK)
            DBGPRINTF("pmrelayed: variable '%s' could not be set, ignored\n", key);
    }
}


BEGINparse2
    uchar *raw;
    int len;
    const int len_prefix = (int)pInst->len_prefix;
    const char *end;
    const char *chunk;
    const char *brace;
    int hdr_len;
    int rest_len;
    struct fjson_tokener *tok = NULL;
    struct fjson_object *hdr = NULL;
    struct relayed_header hdr_vals;
    CODESTARTparse2;
    assert(pMsg->pszRawMsg != NULL);
    raw = pMsg->pszRawMsg;
    len = pMsg->iLenRawMsg;
    end = (const char *)raw + len;

    /* raw is NUL-terminated, so raw[len_prefix] exists once the prefix matched */
    if ((len_prefix > 0 && (len < len_prefix || memcmp(raw, pInst->prefix, len_prefix) != 0)) ||
        raw[len_prefix] != '{') {
        DBGPRINTF("pmrelayed: no header, message left unchanged\n");
        ABORT_FINALIZE(RS_RET_COULD_NOT_PARSE);
    }
    if ((tok = fjson_tokener_new()) == NULL) ABORT_FINALIZE(RS_RET_COULD_NOT_PARSE);
    /* Parse up to each closing brace in turn and stop at the one that ends
     * the object. Given the whole message, the tokener would also consume the
     * whitespace and comments after the object, and a comment would take part
     * of the message with it.
     */
    chunk = (const char *)raw + len_prefix;
    while ((brace = memchr(chunk, '}', end - chunk)) != NULL) {
        hdr = fjson_tokener_parse_ex(tok, chunk, brace + 1 - chunk);
        chunk = brace + 1;
        if (hdr != NULL || fjson_tokener_get_error(tok) != fjson_tokener_continue) break;
    }
    if (hdr == NULL || !fjson_object_is_type(hdr, fjson_type_object)) {
        DBGPRINTF("pmrelayed: no JSON object, message left unchanged\n");
        ABORT_FINALIZE(RS_RET_COULD_NOT_PARSE);
    }
    hdr_len = chunk - (const char *)raw;
    if (hdr_len >= len) {
        DBGPRINTF("pmrelayed: no message after the header, message left unchanged\n");
        ABORT_FINALIZE(RS_RET_COULD_NOT_PARSE);
    }
    read_header(hdr, &hdr_vals);

    /* With imudp, $fromhost-ip, $fromhost and $fromhost-port are only set from
     * the datagram sender when a script or a template first uses one of them,
     * and would then overwrite the restored values. Set them now: resolveDNS()
     * is not public, but every fromhost getter calls it.
     */
    if (pMsg->msgFlags & NEEDS_DNSRESOL) (void)getRcvFromIP(pMsg);
    if (hdr_vals.fromhost_ip != NULL) {
        CHKiRet(MsgSetRcvFromIPText(pMsg, (const uchar *)hdr_vals.fromhost_ip, strlen(hdr_vals.fromhost_ip)));
    }
    if (hdr_vals.fromhost_port != NULL) {
        CHKiRet(MsgSetRcvFromPortText(pMsg, (const uchar *)hdr_vals.fromhost_port, strlen(hdr_vals.fromhost_port)));
    }
    if (hdr_vals.fromhost != NULL) {
        CHKiRet(MsgSetRcvFromText(pMsg, (const uchar *)hdr_vals.fromhost, strlen(hdr_vals.fromhost)));
    }
    if (hdr_vals.has_timegenerated) {
        /* There is no setter for the reception time. Its text forms are only
         * cached when a template or a script first uses it, which cannot have
         * happened before the parsers, so there is nothing to reset.
         * Its Unix form, ttGenTime, is left alone: no property shows it, and
         * the input rate limiters, which may run the parsers before counting
         * a message, must count on the receiver clock.
         */
        pMsg->tRcvdAt = hdr_vals.timegenerated;
        /* The next parsers read timereported from the message. An RFC 3164
         * date has neither a year nor a time zone and keeps those in place:
         * start from the restored time, as on the relay.
         */
        pMsg->tTIMESTAMP = hdr_vals.timegenerated;
    }
    add_variables(pMsg, hdr);

    rest_len = len - hdr_len;
    memmove(raw, raw + hdr_len, rest_len);
    raw[rest_len] = '\0';
    pMsg->iLenRawMsg = rest_len;
    MsgSetMSGoffs(pMsg, 0);

    DBGPRINTF("pmrelayed: header removed, raw message '%.60s'%s\n", raw, rest_len > 60 ? "..." : "");
    iRet = RS_RET_COULD_NOT_PARSE;

finalize_it:
    if (hdr != NULL) fjson_object_put(hdr);
    if (tok != NULL) fjson_tokener_free(tok);
ENDparse2


BEGINmodExit
    CODESTARTmodExit;
    objRelease(glbl, CORE_COMPONENT);
    objRelease(parser, CORE_COMPONENT);
    objRelease(datetime, CORE_COMPONENT);
ENDmodExit


BEGINqueryEtryPt
    CODESTARTqueryEtryPt;
    CODEqueryEtryPt_STD_PMOD2_QUERIES;
    CODEqueryEtryPt_IsCompatibleWithFeature_IF_OMOD_QUERIES;
ENDqueryEtryPt


BEGINmodInit()
    CODESTARTmodInit;
    *ipIFVersProvided = CURR_MOD_IF_VERSION; /* we only support the current interface specification */
    CODEmodInit_QueryRegCFSLineHdlr CHKiRet(objUse(glbl, CORE_COMPONENT));
    CHKiRet(objUse(parser, CORE_COMPONENT));
    CHKiRet(objUse(datetime, CORE_COMPONENT));
    DBGPRINTF("pmrelayed parser init called, compiled with version %s\n", VERSION);
ENDmodInit
