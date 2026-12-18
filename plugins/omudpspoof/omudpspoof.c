/* SPDX-License-Identifier: Apache-2.0 */
/* omudpspoof.c
 *
 * This is a udp-based output module that support spoofing.
 *
 * The module goes back to UDP spoofing code that David Lang contributed in
 * 2009. I then created a "real" rsyslog module out of that code and omfwd.
 * The packet construction and send path has since been reimplemented
 * (2026). I decided to make it a separate module because
 * omfwd already mixes up too many things (TCP & UDP & a different modes,
 * this has historic reasons), it would not be a good idea to also add
 * spoofing to it. And, looking at the requirements, there is little in
 * common between omfwd and this module.
 *
 * Note: I have briefly checked libnet source code and I somewhat have the feeling
 * that under some circumstances we may get into trouble with the lib. For
 * example, it registers an atexit() handler, which should not play nicely
 * with our dynamically loaded modules. Anyhow, I refrain from looking deeper
 * at libnet code, especially as testing does not show any real issues. If some
 * occur, it may be easier to modify libnet for dynamic load environments than
 * using a work-around (as a side not, libnet looks somewhat unmaintained, the CVS
 * I can see on sourceforge dates has no updates done less than 7 years ago).
 * On the other hand, it looks like libnet is thread safe (at least is appropriately
 * compiled, which I hope the standard packages are). So I do not guard calls to
 * it with my own mutex calls.
 * rgerhards, 2009-07-10
 *
 * Copyright 2009-2026 Rainer Gerhards and Adiscon GmbH.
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
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <netinet/in.h>
#include <netdb.h>
#include <fnmatch.h>
#include <assert.h>
#include <errno.h>
#include <ctype.h>
#include <unistd.h>
#include "conf.h"
#include "syslogd-types.h"
#include "srUtils.h"
#include "net.h"
#include "template.h"
#include "msg.h"
#include "cfsysline.h"
#include "module-template.h"
#include "glbl.h"
#include "errmsg.h"
#include "dirty.h"
#include "unicode-helper.h"
#include "debug.h"


#include <libnet.h>


MODULE_TYPE_OUTPUT;
MODULE_TYPE_NOKEEP;
MODULE_CNFNAME("omudpspoof")

/* internal structures
 */
DEF_OMOD_STATIC_DATA;
DEFobjCurrIf(glbl) DEFobjCurrIf(net)

    typedef struct _instanceData {
    uchar *tplName; /* name of assigned template */
    uchar *host;
    uchar *port;
    uchar *sourceTpl;
    int mtu;
    u_short sourcePortStart; /* for sorce port iteration */
    u_short sourcePortEnd;
    int bReportLibnetInitErr; /* help prevent multiple error messages on init err */
    int bReportBadSrcAddr; /* same for unusable spoofed source addresses */
} instanceData;

typedef struct wrkrInstanceData {
    instanceData *pData;
    libnet_t *libnet_handle;
    u_short sourcePort;
    int *pSockArray; /* sockets to use for UDP */
    struct addrinfo *f_addr;
    char errbuf[LIBNET_ERRBUF_SIZE];
} wrkrInstanceData_t;

#define DFLT_SOURCE_PORT_START 32000
#define DFLT_SOURCE_PORT_END 42000
#define SPOOF_MIN_MTU 68 /* smallest MTU every IPv4 link must support (RFC 791) */

typedef struct configSettings_s {
    uchar *tplName; /* name of the default template to use */
    uchar *pszSourceNameTemplate; /* name of the template containing the spoofing address */
    uchar *pszTargetHost;
    uchar *pszTargetPort;
    int iSourcePortStart;
    int iSourcePortEnd;
} configSettings_t;
static configSettings_t cs;

/* action (instance) parameters */
static struct cnfparamdescr actpdescr[] = {{"target", eCmdHdlrGetWord, 1},         {"port", eCmdHdlrGetWord, 0},
                                           {"sourcetemplate", eCmdHdlrGetWord, 0}, {"sourceport.start", eCmdHdlrInt, 0},
                                           {"sourceport.end", eCmdHdlrInt, 0},     {"mtu", eCmdHdlrInt, 0},
                                           {"template", eCmdHdlrGetWord, 0}};
static struct cnfparamblk actpblk = {CNFPARAMBLK_VERSION, sizeof(actpdescr) / sizeof(struct cnfparamdescr), actpdescr};

/* module-global parameters */
static struct cnfparamdescr modpdescr[] = {
    {"template", eCmdHdlrGetWord, 0},
};
static struct cnfparamblk modpblk = {CNFPARAMBLK_VERSION, sizeof(modpdescr) / sizeof(struct cnfparamdescr), modpdescr};

struct modConfData_s {
    rsconf_t *pConf; /* our overall config object */
    uchar *tplName; /* default template */
};

static modConfData_t *loadModConf = NULL; /* modConf ptr to use for the current load process */
static modConfData_t *runModConf = NULL; /* modConf ptr to use for the current exec process */

BEGINinitConfVars /* (re)set config variables to default values */
    CODESTARTinitConfVars;
    cs.tplName = NULL;
    cs.pszSourceNameTemplate = NULL;
    cs.pszTargetHost = NULL;
    cs.pszTargetPort = NULL;
    cs.iSourcePortStart = DFLT_SOURCE_PORT_START;
    cs.iSourcePortEnd = DFLT_SOURCE_PORT_END;
ENDinitConfVars


/* serializes all packet construction and writes through libnet */
static pthread_mutex_t mutLibnet;

/* forward definitions */
static rsRetVal doTryResume(wrkrInstanceData_t *pWrkrData);

/* this function gets the default template. It coordinates action between
 * old-style and new-style configuration parts.
 */
static uchar *getDfltTpl(void) {
    if (loadModConf != NULL && loadModConf->tplName != NULL)
        return loadModConf->tplName;
    else if (cs.tplName == NULL)
        return (uchar *)"RSYSLOG_TraditionalForwardFormat";
    else
        return cs.tplName;
}


/* set the default template to be used
 * This is a module-global parameter, and as such needs special handling. It needs to
 * be coordinated with values set via the v2 config system (rsyslog v6+). What we do
 * is we do not permit this directive after the v2 config system has been used to set
 * the parameter.
 */
static rsRetVal setLegacyDfltTpl(void __attribute__((unused)) * pVal, uchar *newVal) {
    DEFiRet;

    if (loadModConf != NULL && loadModConf->tplName != NULL) {
        free(newVal);
        LogError(0, RS_RET_ERR,
                 "omudpspoof default template already set via module "
                 "global parameter - can no longer be changed");
        ABORT_FINALIZE(RS_RET_ERR);
    }
    free(cs.tplName);
    cs.tplName = newVal;
finalize_it:
    RETiRet;
}

/* Close the UDP sockets.
 * rgerhards, 2009-05-29
 */
static rsRetVal closeUDPSockets(wrkrInstanceData_t *pWrkrData) {
    DEFiRet;
    if (pWrkrData->pSockArray != NULL) {
        net.closeUDPListenSockets(pWrkrData->pSockArray);
        pWrkrData->pSockArray = NULL;
        net.netns_freeaddrinfo(pWrkrData->f_addr);
        pWrkrData->f_addr = NULL;
    }
    RETiRet;
}


/* get the syslog forward port
 * We may change the implementation to try to lookup the port
 * if it is unspecified. So far, we use the IANA default auf 514.
 * rgerhards, 2007-06-28
 */
static inline uchar *getFwdPt(instanceData *pData) {
    return (pData->port == NULL) ? UCHAR_CONSTANT("514") : pData->port;
}


BEGINbeginCnfLoad
    CODESTARTbeginCnfLoad;
    loadModConf = pModConf;
    pModConf->pConf = pConf;
    pModConf->tplName = NULL;
ENDbeginCnfLoad

BEGINsetModCnf
    struct cnfparamvals *pvals = NULL;
    int i;
    CODESTARTsetModCnf;
    pvals = nvlstGetParams(lst, &modpblk, NULL);
    if (pvals == NULL) {
        LogError(0, RS_RET_MISSING_CNFPARAMS,
                 "error processing module "
                 "config parameters [module(...)]");
        ABORT_FINALIZE(RS_RET_MISSING_CNFPARAMS);
    }

    if (Debug) {
        dbgprintf("module (global) param blk for omudpspoof:\n");
        cnfparamsPrint(&modpblk, pvals);
    }

    for (i = 0; i < modpblk.nParams; ++i) {
        if (!pvals[i].bUsed) continue;
        if (!strcmp(modpblk.descr[i].name, "template")) {
            CHKmalloc(loadModConf->tplName = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
            if (cs.tplName != NULL) {
                LogError(0, RS_RET_DUP_PARAM,
                         "omudpspoof: warning: default template "
                         "was already set via legacy directive - may lead to inconsistent "
                         "results.");
            }
        } else {
            dbgprintf(
                "omudpspoof: program error, non-handled "
                "param '%s' in beginCnfLoad\n",
                modpblk.descr[i].name);
        }
    }
finalize_it:
    if (pvals != NULL) cnfparamvalsDestruct(pvals, &modpblk);
ENDsetModCnf

BEGINendCnfLoad
    CODESTARTendCnfLoad;
    loadModConf = NULL; /* done loading */
    /* free legacy config vars */
    free(cs.tplName);
    cs.tplName = NULL;
ENDendCnfLoad

BEGINcheckCnf
    CODESTARTcheckCnf;
ENDcheckCnf

BEGINactivateCnf
    CODESTARTactivateCnf;
    runModConf = pModConf;
ENDactivateCnf

BEGINfreeCnf
    CODESTARTfreeCnf;
    free(pModConf->tplName);
ENDfreeCnf


BEGINcreateInstance
    CODESTARTcreateInstance;
    pData->mtu = 1500;
    pData->bReportLibnetInitErr = 1;
    pData->bReportBadSrcAddr = 1;
ENDcreateInstance


BEGINcreateWrkrInstance
    CODESTARTcreateWrkrInstance;
    pWrkrData->libnet_handle = NULL;
    pWrkrData->sourcePort = pData->sourcePortStart;
ENDcreateWrkrInstance

BEGINisCompatibleWithFeature
    CODESTARTisCompatibleWithFeature;
    if (eFeat == sFEATURERepeatedMsgReduction) iRet = RS_RET_OK;
ENDisCompatibleWithFeature


BEGINfreeInstance
    CODESTARTfreeInstance;
    /* final cleanup */
    free(pData->tplName);
    free(pData->port);
    free(pData->host);
    free(pData->sourceTpl);
ENDfreeInstance

BEGINfreeWrkrInstance
    CODESTARTfreeWrkrInstance;
    closeUDPSockets(pWrkrData);
    if (pWrkrData->libnet_handle != NULL) libnet_destroy(pWrkrData->libnet_handle);
ENDfreeWrkrInstance


BEGINdbgPrintInstInfo
    CODESTARTdbgPrintInstInfo;
    DBGPRINTF("%s", pData->host);
ENDdbgPrintInstInfo


/* Raw UDP/IPv4 sending with a spoofed source address.
 *
 * libnet builds packets from protocol blocks ("ptags"). A datagram that fits
 * into one IP packet (mtu) is sent as a UDP block plus an IPv4 block. Larger
 * datagrams are fragmented here: the first IP fragment carries the UDP
 * header and the start of the payload, each further fragment carries only
 * payload. Fragment offsets count in units of 8 bytes and include the UDP
 * header, as IP sees it as payload of the first fragment.
 *
 * All libnet calls run under mutLibnet.
 */
#define SPOOF_IP_TOS 0
#define SPOOF_IP_TTL 64
/* largest UDP payload that fits a reassembled IPv4 datagram:
 * 65535 - 20 (IP header) - 8 (UDP header)
 */
#define SPOOF_MAX_UDP_PAYLOAD 65507

/* return the source port for the next datagram; ports cycle through
 * [sourcePortStart+1 .. sourcePortEnd] and then restart at sourcePortStart.
 */
static u_short ATTR_NONNULL() next_source_port(wrkrInstanceData_t *const pWrkrData) {
    const instanceData *const pData = pWrkrData->pData;
    if (pWrkrData->sourcePort < pData->sourcePortStart || pWrkrData->sourcePort >= pData->sourcePortEnd) {
        pWrkrData->sourcePort = pData->sourcePortStart;
    } else {
        ++pWrkrData->sourcePort;
    }
    return pWrkrData->sourcePort;
}

/* the IP identification shared by all fragments of one datagram. It must not
 * be zero: libnet replaces a zero id with its own, changing value, which would
 * give each fragment a different id.
 */
static uint16_t new_ip_id(void) {
    return (uint16_t)(1 + libnet_get_prand(LIBNET_PR16));
}

/* add an IPv4 header block. ipLen is the total IP packet length, payload may
 * be NULL if a UDP block precedes it in the packet.
 */
#ifdef __GNUC__
    #pragma GCC diagnostic push
    #pragma GCC diagnostic ignored "-Wcast-align"
#endif
static libnet_ptag_t ATTR_NONNULL(1, 2) add_ipv4_block(libnet_t *const lnet,
                                                       const struct sockaddr_in *const dst,
                                                       const uint32_t srcAddr,
                                                       const uint16_t ipId,
                                                       const uint16_t fragField,
                                                       const unsigned ipLen,
                                                       const char *const payload,
                                                       const unsigned payloadLen) {
    return libnet_build_ipv4(ipLen, SPOOF_IP_TOS, ipId, fragField, SPOOF_IP_TTL, IPPROTO_UDP, 0, srcAddr,
                             dst->sin_addr.s_addr, (uint8_t *)payload, payloadLen, lnet, LIBNET_PTAG_INITIALIZER);
}

/* send the first (or only) packet of a datagram: UDP header plus as much
 * payload as fits. Returns the number of payload bytes sent or -1.
 */
static int ATTR_NONNULL() send_head_packet(libnet_t *const lnet,
                                           const struct sockaddr_in *const dst,
                                           const uint32_t srcAddr,
                                           const u_short srcPort,
                                           const uint16_t ipId,
                                           const unsigned maxFragPayload,
                                           const char *const msg,
                                           const unsigned len) {
    const int fragmented = (len > maxFragPayload - LIBNET_UDP_H);
    const unsigned headLen = fragmented ? maxFragPayload - LIBNET_UDP_H : len;
    const unsigned wantLen = LIBNET_IPV4_H + LIBNET_UDP_H + headLen;
    libnet_ptag_t udpTag;

    libnet_clear_packet(lnet);
    DBGPRINTF("omudpspoof: head packet: fragmented %d, payload %u of %u, max fragment payload %u\n", fragmented,
              headLen, len, maxFragPayload);
    /* libnet expects ports in host byte order; the UDP length covers the
     * whole datagram even if only its start is in this packet.
     */
    udpTag = libnet_build_udp(srcPort, ntohs(dst->sin_port), LIBNET_UDP_H + len, 0, (uint8_t *)msg, headLen, lnet,
                              LIBNET_PTAG_INITIALIZER);
    if (udpTag == -1) {
        DBGPRINTF("omudpspoof: libnet_build_udp() failed: %s\n", libnet_geterror(lnet));
        return -1;
    }
    if (add_ipv4_block(lnet, dst, srcAddr, ipId, fragmented ? IP_MF : 0, wantLen, NULL, 0) == -1) {
        DBGPRINTF("omudpspoof: libnet_build_ipv4() failed: %s\n", libnet_geterror(lnet));
        return -1;
    }
    if (fragmented) {
        /* libnet can only checksum the part of the datagram it sees */
        libnet_toggle_checksum(lnet, udpTag, LIBNET_OFF);
    }

    const int written = libnet_write(lnet);
    if (written == -1) {
        DBGPRINTF("omudpspoof: head packet not sent (datagram len %u): %s\n", len, libnet_geterror(lnet));
        return -1;
    }
    if (written != (int)wantLen) {
        /* note: libnet_t.fd is libnet-internal; it helps matching strace output */
        DBGPRINTF("omudpspoof: head packet short write, %d of %u bytes, fd %d: %s\n", written, wantLen, lnet->fd,
                  libnet_geterror(lnet));
    }
    return (int)headLen;
}

/* send the remaining payload msg[offs..len) as IP fragments.
 * Returns RS_RET_OK or RS_RET_ERR if a fragment could not be built or sent.
 */
static rsRetVal ATTR_NONNULL() send_tail_fragments(libnet_t *const lnet,
                                                   const struct sockaddr_in *const dst,
                                                   const uint32_t srcAddr,
                                                   const uint16_t ipId,
                                                   const unsigned maxFragPayload,
                                                   const char *const msg,
                                                   const unsigned len,
                                                   unsigned offs) {
    while (offs < len) {
        const unsigned left = len - offs;
        const unsigned fragLen = (left > maxFragPayload) ? maxFragPayload : left;
        const uint16_t fragField = (uint16_t)(((offs + LIBNET_UDP_H) / 8) | ((left > maxFragPayload) ? IP_MF : 0));

        libnet_clear_packet(lnet);
        DBGPRINTF("omudpspoof: fragment: more %d, offset %u, len %u\n", (fragField & IP_MF) != 0, offs + LIBNET_UDP_H,
                  fragLen);
        if (add_ipv4_block(lnet, dst, srcAddr, ipId, fragField, LIBNET_IPV4_H + fragLen, msg + offs, fragLen) == -1) {
            DBGPRINTF("omudpspoof: libnet_build_ipv4() failed for fragment: %s\n", libnet_geterror(lnet));
            return RS_RET_ERR;
        }
        const int written = libnet_write(lnet);
        if (written != (int)(LIBNET_IPV4_H + fragLen)) {
            DBGPRINTF("omudpspoof: fragment at offset %u not sent (%d of %u bytes): %s\n", offs, written,
                      LIBNET_IPV4_H + fragLen, libnet_geterror(lnet));
            return RS_RET_ERR;
        }
        offs += fragLen;
    }
    return RS_RET_OK;
}
#ifdef __GNUC__
    #pragma GCC diagnostic pop
#endif

/* send one message to the first target address that accepts it.
 * pszSourcename is the spoofed IPv4 source address in text form.
 */
static rsRetVal UDPSend(wrkrInstanceData_t *pWrkrData, uchar *pszSourcename, char *msg, size_t len) {
    struct in_addr srcAddr;
    instanceData *pData;
    int bLocked = 0;
    DEFiRet;

    if (pWrkrData->pSockArray == NULL) {
        CHKiRet(doTryResume(pWrkrData));
    }
    pData = pWrkrData->pData;

    /* the mutex also guards bReportBadSrcAddr, which all workers share */
    d_pthread_mutex_lock(&mutLibnet);
    bLocked = 1;
    if (inet_pton(AF_INET, (char *)pszSourcename, &srcAddr) != 1) {
        /* the message is dropped, but reported as processed: a data error
         * return would make the action framework log every single message,
         * defeating the one-time report below.
         */
        DBGPRINTF("omudpspoof: discarding message, invalid source address '%s'\n", pszSourcename);
        if (pData->bReportBadSrcAddr) {
            LogError(0, RS_RET_INVALID_VALUE,
                     "omudpspoof: source address '%s' is not a valid IPv4 address - "
                     "message discarded; further such messages are suppressed until a "
                     "valid source address is seen",
                     pszSourcename);
            pData->bReportBadSrcAddr = 0;
        }
        FINALIZE;
    }
    pData->bReportBadSrcAddr = 1;

    if (len > SPOOF_MAX_UDP_PAYLOAD) {
        DBGPRINTF("omudpspoof: msg with length %zu truncated to %d bytes: '%.768s'\n", len, SPOOF_MAX_UDP_PAYLOAD, msg);
        len = SPOOF_MAX_UDP_PAYLOAD;
    }
    const u_short srcPort = next_source_port(pWrkrData);
    const uint16_t ipId = new_ip_id();
    /* IP fragment payloads must be multiples of 8 bytes */
    const unsigned maxFragPayload = ((unsigned)pData->mtu - LIBNET_IPV4_H) & ~0x07u;

    for (struct addrinfo *r = pWrkrData->f_addr; r != NULL; r = r->ai_next) {
        if (r->ai_family != AF_INET) {
            continue; /* spoofing is implemented for IPv4 only */
        }
        const struct sockaddr_in *const dst = (const struct sockaddr_in *)(void *)r->ai_addr;
        const int sent = send_head_packet(pWrkrData->libnet_handle, dst, srcAddr.s_addr, srcPort, ipId, maxFragPayload,
                                          msg, (unsigned)len);
        if (sent < 0) {
            continue; /* try the next address of the target */
        }
        /* if a fragment fails, the receiver cannot reassemble the datagram;
         * send it again to the next address of the target, if there is one.
         */
        if (send_tail_fragments(pWrkrData->libnet_handle, dst, srcAddr.s_addr, ipId, maxFragPayload, msg, (unsigned)len,
                                (unsigned)sent) == RS_RET_OK) {
            break;
        }
    }

finalize_it:
    if (iRet != RS_RET_OK) {
        if (pWrkrData->libnet_handle != NULL) {
            libnet_destroy(pWrkrData->libnet_handle);
            pWrkrData->libnet_handle = NULL;
        }
    }
    if (bLocked) {
        d_pthread_mutex_unlock(&mutLibnet);
    }
    RETiRet;
}

/* try to resume connection if it is not ready
 * rgerhards, 2007-08-02
 */
static rsRetVal doTryResume(wrkrInstanceData_t *pWrkrData) {
    int iErr;
    struct addrinfo *res;
    struct addrinfo hints;
    instanceData *pData;
    DEFiRet;

    if (pWrkrData->pSockArray != NULL) FINALIZE;
    pData = pWrkrData->pData;

    if (pWrkrData->libnet_handle == NULL) {
        /* raw IPv4 injection; opening the raw socket needs root
         * (CAP_NET_RAW). libnet chooses the interface.
         */
        pWrkrData->libnet_handle = libnet_init(LIBNET_RAW4, NULL, pWrkrData->errbuf);

        if (pWrkrData->libnet_handle == NULL) {
            if (pData->bReportLibnetInitErr) {
                LogError(0, RS_RET_ERR_LIBNET_INIT,
                         "omudpsoof: error "
                         "initializing libnet - are you running as root?");
                pData->bReportLibnetInitErr = 0;
            }
            ABORT_FINALIZE(RS_RET_ERR_LIBNET_INIT);
        }
    }
    DBGPRINTF("omudpspoof: libnet_init() ok\n");
    pData->bReportLibnetInitErr = 1;

    /* The remote address is not yet known and needs to be obtained */
    DBGPRINTF("omudpspoof trying resume for '%s'\n", pData->host);
    memset(&hints, 0, sizeof(hints));
    /* port must be numeric, because config file syntax requires this */
    hints.ai_flags = AI_NUMERICSERV;
    hints.ai_family = glbl.GetDefPFFamily(runModConf->pConf);
    hints.ai_socktype = SOCK_DGRAM;
    if ((iErr = (net.netns_getaddrinfo((char *)pData->host, (char *)getFwdPt(pData), &hints, &res, NULL))) != 0) {
        DBGPRINTF("could not get addrinfo for hostname '%s':'%s': %d%s\n", pData->host, getFwdPt(pData), iErr,
                  net.netns_gai_strerror(iErr));
        ABORT_FINALIZE(RS_RET_SUSPENDED);
    }
    DBGPRINTF("%s found, resuming.\n", pData->host);
    pWrkrData->f_addr = res;
    pWrkrData->pSockArray = net.netns_create_udp_socket((uchar *)pData->host, NULL, 0, 0, 0, 0, 0, NULL, NULL);

finalize_it:
    if (iRet != RS_RET_OK) {
        if (pWrkrData->f_addr != NULL) {
            net.netns_freeaddrinfo(pWrkrData->f_addr);
            pWrkrData->f_addr = NULL;
        }
        iRet = RS_RET_SUSPENDED;
    }

    RETiRet;
}

BEGINtryResume
    CODESTARTtryResume;
    iRet = doTryResume(pWrkrData);
ENDtryResume

BEGINdoAction
    char *psz; /* temporary buffering */
    unsigned l;
    int iMaxLine;
    CODESTARTdoAction;
    CHKiRet(doTryResume(pWrkrData));

    DBGPRINTF(" %s:%s/omudpspoof, src '%s', msg strt '%.256s'\n", pWrkrData->pData->host, getFwdPt(pWrkrData->pData),
              ppString[1], ppString[0]);

    iMaxLine = glbl.GetMaxLine(runModConf->pConf);
    psz = (char *)ppString[0];
    l = strlen((char *)psz);
    if ((int)l > iMaxLine) l = iMaxLine;

    CHKiRet(UDPSend(pWrkrData, ppString[1], psz, l));

finalize_it:
ENDdoAction


static void setInstParamDefaults(instanceData *pData) {
    pData->tplName = NULL;
    pData->sourcePortStart = DFLT_SOURCE_PORT_START;
    pData->sourcePortEnd = DFLT_SOURCE_PORT_END;
    pData->host = NULL;
    pData->port = NULL;
    pData->sourceTpl = (uchar *)strdup("RSYSLOG_omudpspoofDfltSourceTpl");
    pData->mtu = 1500;
}

BEGINnewActInst
    struct cnfparamvals *pvals;
    uchar *tplToUse;
    int i;
    CODESTARTnewActInst;
    DBGPRINTF("newActInst (omudpspoof)\n");

    pvals = nvlstGetParams(lst, &actpblk, NULL);
    if (pvals == NULL) {
        LogError(0, RS_RET_MISSING_CNFPARAMS,
                 "omudpspoof: mandatory "
                 "parameters missing");
        ABORT_FINALIZE(RS_RET_MISSING_CNFPARAMS);
    }

    if (Debug) {
        dbgprintf("action param blk in omudpspoof:\n");
        cnfparamsPrint(&actpblk, pvals);
    }

    CHKiRet(createInstance(&pData));
    setInstParamDefaults(pData);

    for (i = 0; i < actpblk.nParams; ++i) {
        if (!pvals[i].bUsed) continue;
        if (!strcmp(actpblk.descr[i].name, "target")) {
            CHKmalloc(pData->host = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "port")) {
            CHKmalloc(pData->port = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "sourcetemplate")) {
            free(pData->sourceTpl);
            CHKmalloc(pData->sourceTpl = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "sourceport.start")) {
            pData->sourcePortStart = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "sourceport.end")) {
            pData->sourcePortEnd = pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "mtu")) {
            if (pvals[i].val.d.n < SPOOF_MIN_MTU || pvals[i].val.d.n > 65535) {
                LogError(0, RS_RET_INVALID_VALUE, "omudpspoof: mtu %lld is outside the valid range %d..65535",
                         (long long)pvals[i].val.d.n, SPOOF_MIN_MTU);
                ABORT_FINALIZE(RS_RET_INVALID_VALUE);
            }
            pData->mtu = pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "template")) {
            CHKmalloc(pData->tplName = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else {
            DBGPRINTF(
                "omudpspoof: program error, non-handled "
                "param '%s'\n",
                actpblk.descr[i].name);
        }
    }
    CODE_STD_STRING_REQUESTnewActInst(2);

    tplToUse = ustrdup((pData->tplName == NULL) ? getDfltTpl() : pData->tplName);
    CHKiRet(OMSRsetEntry(*ppOMSR, 0, tplToUse, OMSR_NO_RQD_TPL_OPTS));
    CHKiRet(OMSRsetEntry(*ppOMSR, 1, ustrdup(pData->sourceTpl), OMSR_NO_RQD_TPL_OPTS));

    CODE_STD_FINALIZERnewActInst;
    cnfparamvalsDestruct(pvals, &actpblk);
ENDnewActInst


BEGINparseSelectorAct
    uchar *sourceTpl;
    CODESTARTparseSelectorAct;
    CODE_STD_STRING_REQUESTparseSelectorAct(2)
        /* first check if this config line is actually for us */
        if (strncmp((char *)p, ":omudpspoof:", sizeof(":omudpspoof:") - 1)) {
        ABORT_FINALIZE(RS_RET_CONFLINE_UNPROCESSED);
    }

    /* ok, if we reach this point, we have something for us */
    p += sizeof(":omudpspoof:") - 1; /* eat indicator sequence  (-1 because of '\0'!) */
    CHKiRet(createInstance(&pData));

    sourceTpl = (cs.pszSourceNameTemplate == NULL) ? UCHAR_CONSTANT("RSYSLOG_omudpspoofDfltSourceTpl")
                                                   : cs.pszSourceNameTemplate;

    if (cs.pszTargetHost == NULL) {
        LogError(0, NO_ERRCODE,
                 "No $ActionOMUDPSpoofTargetHost given, can not continue "
                 "with this action.");
        ABORT_FINALIZE(RS_RET_HOST_NOT_SPECIFIED);
    }

    /* fill instance properties */
    CHKmalloc(pData->host = ustrdup(cs.pszTargetHost));
    if (cs.pszTargetPort == NULL)
        pData->port = NULL;
    else
        CHKmalloc(pData->port = ustrdup(cs.pszTargetPort));
    CHKiRet(OMSRsetEntry(*ppOMSR, 1, ustrdup(sourceTpl), OMSR_NO_RQD_TPL_OPTS));
    pData->sourcePortStart = cs.iSourcePortStart;
    pData->sourcePortEnd = cs.iSourcePortEnd;

    /* process template */
    CHKiRet(cflineParseTemplateName(&p, *ppOMSR, 0, OMSR_NO_RQD_TPL_OPTS, getDfltTpl()));

    CODE_STD_FINALIZERparseSelectorAct
ENDparseSelectorAct


/* a common function to free our configuration variables - used both on exit
 * and on $ResetConfig processing. -- rgerhards, 2008-05-16
 */
static void freeConfigVars(void) {
    free(cs.tplName);
    cs.tplName = NULL;
    free(cs.pszTargetHost);
    cs.pszTargetHost = NULL;
    free(cs.pszTargetPort);
    cs.pszTargetPort = NULL;
}


BEGINmodExit
    CODESTARTmodExit;
    pthread_mutex_destroy(&mutLibnet);
    /* release what we no longer need */
    objRelease(glbl, CORE_COMPONENT);
    objRelease(net, LM_NET_FILENAME);
    freeConfigVars();
ENDmodExit


BEGINqueryEtryPt
    CODESTARTqueryEtryPt;
    CODEqueryEtryPt_STD_OMOD_QUERIES;
    CODEqueryEtryPt_STD_OMOD8_QUERIES;
    CODEqueryEtryPt_STD_CONF2_OMOD_QUERIES;
    CODEqueryEtryPt_STD_CONF2_QUERIES;
    CODEqueryEtryPt_STD_CONF2_setModCnf_QUERIES;
ENDqueryEtryPt


/* Reset config variables for this module to default values.
 * rgerhards, 2008-03-28
 */
static rsRetVal resetConfigVariables(uchar __attribute__((unused)) * pp, void __attribute__((unused)) * pVal) {
    freeConfigVars();
    /* we now must reset all non-string values */
    cs.iSourcePortStart = DFLT_SOURCE_PORT_START;
    cs.iSourcePortEnd = DFLT_SOURCE_PORT_END;
    return RS_RET_OK;
}


BEGINmodInit()
    CODESTARTmodInit;
    INITLegCnfVars;
    *ipIFVersProvided = CURR_MOD_IF_VERSION; /* we only support the current interface specification */
    CODEmodInit_QueryRegCFSLineHdlr CHKiRet(objUse(glbl, CORE_COMPONENT));
    CHKiRet(objUse(net, LM_NET_FILENAME));

    pthread_mutex_init(&mutLibnet, NULL);

    CHKiRet(
        regCfSysLineHdlr((uchar *)"actionomudpspoofdefaulttemplate", 0, eCmdHdlrGetWord, setLegacyDfltTpl, NULL, NULL));
    CHKiRet(regCfSysLineHdlr((uchar *)"actionomudpspoofsourcenametemplate", 0, eCmdHdlrGetWord, NULL,
                             &cs.pszSourceNameTemplate, NULL));
    CHKiRet(regCfSysLineHdlr((uchar *)"actionomudpspooftargethost", 0, eCmdHdlrGetWord, NULL, &cs.pszTargetHost, NULL));
    CHKiRet(regCfSysLineHdlr((uchar *)"actionomudpspooftargetport", 0, eCmdHdlrGetWord, NULL, &cs.pszTargetPort, NULL));
    CHKiRet(
        regCfSysLineHdlr((uchar *)"actionomudpspoofsourceportstart", 0, eCmdHdlrInt, NULL, &cs.iSourcePortStart, NULL));
    CHKiRet(regCfSysLineHdlr((uchar *)"actionomudpspoofsourceportend", 0, eCmdHdlrInt, NULL, &cs.iSourcePortEnd, NULL));
    CHKiRet(omsdRegCFSLineHdlr((uchar *)"resetconfigvariables", 1, eCmdHdlrCustomHandler, resetConfigVariables, NULL,
                               STD_LOADABLE_MODULE_ID));
ENDmodInit

/* vim:set ai:
 */
