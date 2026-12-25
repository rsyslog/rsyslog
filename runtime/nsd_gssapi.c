/* SPDX-License-Identifier: Apache-2.0 */

/* Copyright 2026 Rainer Gerhards and Adiscon GmbH.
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

/**
 * @file nsd_gssapi.c
 * @brief Kerberos record protection for rsyslog network streams.
 */
/* Opt-in Kerberos netstream prototype. The TCP driver owns the socket.
 * Each accepted connection or output worker exclusively owns one GSS stream.
 * Input progresses through tcpsrv readiness notifications. Output waits on
 * its worker, where omfwd expects a synchronous plaintext consumption count. */
#include "config.h"
#include <assert.h>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <stdlib.h>
#include <strings.h>
#include <sys/socket.h>

#include "rsyslog.h"
#include "syslogd-types.h"
#include "module-template.h"
#include "obj.h"
#include "errmsg.h"
#include "net.h"
#include "nsd_ptcp.h"
#include "gss_stream.h"

MODULE_TYPE_LIB
MODULE_TYPE_NOKEEP;
DEFobjStaticHelpers;
DEFobjCurrIf(nsd_ptcp)

    enum protocol_selection {
        SELECT_UNDECIDED,
        SELECT_PLAIN,
        SELECT_GSS,
        SELECT_PLAIN_AFTER_IDLE
    };

typedef struct {
    BEGINobjInstance
        ;
        nsd_t *tcp;
        gss_stream_t *stream;
        int encrypt;
        char *service;
        unsigned timeout_secs;
        int allow_gss, allow_plain;
        enum protocol_selection selected;
        int64_t select_deadline_ms;
        unsigned char prefix[4];
        size_t prefix_used, prefix_sent;
} nsd_gssapi_t;
typedef nsd_if_t nsd_gssapi_if_t;
PROTOTYPEObjFull(nsd_gssapi);

static nsd_gssapi_t *driver(nsd_t *nsd) {
    return (nsd_gssapi_t *)nsd;
}

/** Transfer ownership of the TCP driver to the new wrapper on success. */
static rsRetVal adopt_tcp(nsd_gssapi_t **result, nsd_t *tcp) {
    nsd_gssapi_t *self = calloc(1, sizeof(*self));
    if (self == NULL) return RS_RET_OUT_OF_MEMORY;
    objConstructSetObjInfo(self);
    self->encrypt = 1;
    self->timeout_secs = 10;
    self->allow_gss = 1;
    self->tcp = tcp;
    *result = self;
    return RS_RET_OK;
}

/** Create the TCP driver and its wrapper before opening a listener or connection. */
rsRetVal nsd_gssapiConstruct(nsd_gssapi_t **result) {
    nsd_t *tcp = NULL;
    rsRetVal rc = nsd_ptcp.Construct(&tcp);
    if (rc != RS_RET_OK) return rc;
    rc = adopt_tcp(result, tcp);
    if (rc != RS_RET_OK) nsd_ptcp.Destruct(&tcp);
    return rc;
}

static rsRetVal construct(nsd_t **result) {
    nsd_gssapi_t *self;
    rsRetVal rc = nsd_gssapiConstruct(&self);
    if (rc == RS_RET_OK) *result = (nsd_t *)self;
    return rc;
}

BEGINobjDestruct(nsd_gssapi)
    CODESTARTobjDestruct(nsd_gssapi);
    gss_stream_free(pThis->stream);
    free(pThis->service);
    if (pThis->tcp != NULL) nsd_ptcp.Destruct(&pThis->tcp);
ENDobjDestruct(nsd_gssapi)

static rsRetVal destruct(nsd_t **result) {
    nsd_gssapi_t *self = driver(*result);
    rsRetVal rc = nsd_gssapiDestruct(&self);
    *result = NULL;
    return rc;
}

/** Attach the GSS context to the connected socket; the TCP driver owns the descriptor. */
static rsRetVal open_stream(nsd_gssapi_t *self, enum gss_stream_role role, const char *host) {
    int fd;
    rsRetVal rc = nsd_ptcp.GetSock(self->tcp, &fd);
    if (rc != RS_RET_OK) return rc;
#ifndef MSG_DONTWAIT
    /* The TCP subdriver can return a blocking outbound socket. On systems
     * without per-call nonblocking I/O, prepare our descriptor before use. */
    const int flags = fcntl(fd, F_GETFL);
    if (flags == -1 || (!(flags & O_NONBLOCK) && fcntl(fd, F_SETFL, flags | O_NONBLOCK) == -1)) {
        LogError(errno, RS_RET_IO_ERROR, "gssapi stream: setting nonblocking socket mode");
        return RS_RET_IO_ERROR;
    }
#endif
    self->stream = gss_stream_new(fd, role, self->service, host, self->encrypt, (uint64_t)self->timeout_secs * 1000);
    if (self->stream == NULL) {
        LogError(errno, RS_RET_GSS_ERR, "gssapi stream: initializing connection");
        return RS_RET_GSS_ERR;
    }
    return RS_RET_OK;
}

static rsRetVal connect_stream2(nsd_t *nsd, const nsd_connect_params_t *params) {
    nsd_gssapi_t *self = driver(nsd);
    rsRetVal rc = nsd_ptcp.Connect2(self->tcp, params);
    if (rc != RS_RET_OK) return rc;
    return open_stream(self, GSS_STREAM_INITIATOR, (const char *)params->host);
}

static rsRetVal connect_stream(nsd_t *nsd, int family, uchar *port, uchar *host, char *device) {
    const nsd_connect_params_t params = {NSD_CONNECT_PARAMS_VERSION, family, port, host, device, NULL, NULL, 0};
    return connect_stream2(nsd, &params);
}

/** Create a separate protection context for each accepted connection. */
static rsRetVal accept_stream(nsd_t *nsd, nsd_t **result, char *info) {
    nsd_gssapi_t *listener = driver(nsd);
    nsd_t *tcp = NULL;
    rsRetVal rc = nsd_ptcp.AcceptConnReq(listener->tcp, &tcp, info);
    if (rc != RS_RET_OK) return rc;
    nsd_gssapi_t *child;
    rc = adopt_tcp(&child, tcp);
    if (rc != RS_RET_OK) {
        nsd_ptcp.Destruct(&tcp);
        return rc;
    }
    child->encrypt = listener->encrypt;
    rc = open_stream(child, GSS_STREAM_ACCEPTOR, NULL);
    if (rc != RS_RET_OK) {
        nsd_gssapiDestruct(&child);
        return rc;
    }
    *result = (nsd_t *)child;
    return RS_RET_OK;
}

static rsRetVal stream_status(gss_stream_t *stream, enum gss_stream_result status) {
    switch (status) {
        case GSS_STREAM_OK:
            return RS_RET_OK;
        case GSS_STREAM_EOF:
            return RS_RET_CLOSED;
        case GSS_STREAM_AGAIN:
            return RS_RET_RETRY;
        case GSS_STREAM_ERROR:
        default:
            LogError(0, RS_RET_GSS_ERR, "gssapi stream: %s", gss_stream_error(stream));
            return RS_RET_GSS_ERR;
    }
}

static int64_t monotonic_ms(void) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return -1;
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static rsRetVal receive(nsd_t *nsd, uchar *buf, ssize_t *len, int *oserr, unsigned *direction) {
    nsd_gssapi_t *self = driver(nsd);
    if (!self->selected && self->select_deadline_ms && monotonic_ms() >= self->select_deadline_ms) {
        self->select_deadline_ms = 0;
        self->selected = SELECT_PLAIN_AFTER_IDLE;
        gss_stream_free(self->stream);
        self->stream = NULL;
    }
    if ((!self->selected || self->selected == SELECT_PLAIN_AFTER_IDLE) && self->allow_plain) {
        int fd;
        rsRetVal rc = nsd_ptcp.GetSock(self->tcp, &fd);
        if (rc != RS_RET_OK) return rc;
        int flags = 0;
#ifdef MSG_DONTWAIT
        flags |= MSG_DONTWAIT;
#endif
        for (;;) {
            ssize_t n = recv(fd, self->prefix + self->prefix_used, sizeof(self->prefix) - self->prefix_used, flags);
            if (n < 0 && errno == EINTR) continue;
            if (n < 0 && (errno == EAGAIN
#if EWOULDBLOCK != EAGAIN
                          || errno == EWOULDBLOCK
#endif
                          )) {
                if (self->select_deadline_ms && monotonic_ms() >= self->select_deadline_ms) {
                    self->select_deadline_ms = 0;
                    self->selected = SELECT_PLAIN_AFTER_IDLE; /* preserve an incomplete prefix */
                    gss_stream_free(self->stream);
                    self->stream = NULL;
                }
                *len = 0;
                *oserr = 0;
                *direction = NSDSEL_RD;
                return RS_RET_RETRY;
            }
            if (n < 0) {
                *oserr = errno;
                return RS_RET_IO_ERROR;
            }
            if (n == 0) {
                if (!self->prefix_used) return RS_RET_CLOSED;
                self->selected = SELECT_PLAIN;
                break;
            }
            self->prefix_used += (size_t)n;
            /* The smallest length with this prefix already exceeds the
             * supported token size: it cannot be a GSS handshake. */
            uint64_t minimum = 0;
            for (size_t i = 0; i < self->prefix_used; ++i) minimum = (minimum << 8) | self->prefix[i];
            minimum <<= 8 * (sizeof(self->prefix) - self->prefix_used);
            if (minimum > GSS_STREAM_HANDSHAKE_LIMIT) {
                self->selected = SELECT_PLAIN;
                break;
            }
            if (self->prefix_used == sizeof(self->prefix)) {
                uint32_t wire;
                memcpy(&wire, self->prefix, sizeof(wire));
                uint32_t length = ntohl(wire);
                if (length == 0 || length > GSS_STREAM_HANDSHAKE_LIMIT) {
                    self->selected = SELECT_PLAIN;
                    break;
                }
                if (!self->allow_gss || self->selected == SELECT_PLAIN_AFTER_IDLE) return RS_RET_HOST_NOT_PERMITTED;
                if (gss_stream_initial_header(self->stream, self->prefix) != 0) return RS_RET_GSS_ERR;
                self->prefix_used = 0;
                self->selected = SELECT_GSS;
                break;
            }
        }
        if (self->selected == SELECT_PLAIN) {
            gss_stream_free(self->stream);
            self->stream = NULL;
        }
    }
    if (self->selected == SELECT_PLAIN) {
        if (self->prefix_sent < self->prefix_used) {
            size_t remain = self->prefix_used - self->prefix_sent;
            size_t count = (size_t)*len < remain ? (size_t)*len : remain;
            memcpy(buf, self->prefix + self->prefix_sent, count);
            self->prefix_sent += count;
            *len = (ssize_t)count;
            *oserr = 0;
            *direction = NSDSEL_RD;
            return RS_RET_OK;
        }
        return nsd_ptcp.Rcv(self->tcp, buf, len, oserr, direction);
    }
    gss_stream_t *stream = self->stream;
    size_t received = 0;
    enum gss_stream_result status = gss_stream_recv(stream, buf, *len, &received);
    *len = (ssize_t)received;
    *oserr = 0;
    *direction = gss_stream_events(stream) == POLLOUT ? NSDSEL_WR : NSDSEL_RD;
    return stream_status(stream, status);
}

static int timeout_ms(nsd_t *nsd) {
    nsd_gssapi_t *self = driver(nsd);
    /* Mixed-mode expiry selects plaintext; tcpsrv treats driver deadlines as
     * fatal socket shutdowns, so do not publish the selection deadline here. */
    if (!self->selected && self->allow_plain) return -1;
    return self->stream == NULL ? -1 : gss_stream_timeout_ms(self->stream);
}

static rsRetVal send_stream(nsd_t *nsd, uchar *buf, ssize_t *len) {
    nsd_gssapi_t *self = driver(nsd);
    gss_stream_t *stream = self->stream;
    struct pollfd ready = {0};
    rsRetVal rc = nsd_ptcp.GetSock(self->tcp, &ready.fd);
    if (rc != RS_RET_OK) return rc;
    /* A pending record must be retried with the same plaintext prefix.
     * omfwd saves partial-write offsets only for hash pools. Finish this
     * record within its deadline before returning a consumption count. */
    const size_t requested = (size_t)*len;
    *len = 0;
    for (;;) {
        size_t consumed = 0;
        enum gss_stream_result status = gss_stream_send(stream, buf, requested, &consumed);
        if (status != GSS_STREAM_AGAIN) {
            *len = (ssize_t)consumed;
            return stream_status(stream, status);
        }
        ready.events = gss_stream_events(stream);
        if (poll(&ready, 1, gss_stream_timeout_ms(stream)) < 0 && errno != EINTR) {
            LogError(errno, RS_RET_IO_ERROR, "gssapi stream: waiting for peer");
            return RS_RET_IO_ERROR;
        }
    }
}

static rsRetVal set_gss_parameters(
    nsd_t *nsd, const char *service, unsigned timeout_secs, int allow_gss, int allow_plain) {
    nsd_gssapi_t *self = driver(nsd);
    char *copy = service == NULL ? NULL : strdup(service);
    if (service != NULL && copy == NULL) return RS_RET_OUT_OF_MEMORY;
    if ((!allow_gss && !allow_plain) || self->selected) {
        free(copy);
        return RS_RET_VALUE_NOT_SUPPORTED;
    }
    free(self->service);
    self->service = copy;
    self->timeout_secs = timeout_secs;
    self->allow_gss = !!allow_gss;
    self->allow_plain = !!allow_plain;
    self->select_deadline_ms = 0;
    if (allow_gss && allow_plain && self->stream != NULL) {
        int64_t now = monotonic_ms();
        if (now < 0) return RS_RET_IO_ERROR;
        /* Legacy mixed listeners switch to plaintext after one idle second. */
        self->select_deadline_ms = now + 1000;
    }
    if (self->stream != NULL) {
        gss_stream_free(self->stream);
        self->stream = NULL;
        return open_stream(self, GSS_STREAM_ACCEPTOR, NULL);
    }
    return RS_RET_OK;
}

static int is_gss_plain(nsd_t *nsd) {
    return driver(nsd)->selected == SELECT_PLAIN;
}

static rsRetVal mode(nsd_t *nsd ATTR_UNUSED, int value) {
    return value == 1 ? RS_RET_OK : RS_RET_INVALID_DRVR_MODE;
}

static rsRetVal auth_mode(nsd_t *nsd, uchar *value) {
    if (value == NULL || strcasecmp((char *)value, "encryption") == 0) {
        driver(nsd)->encrypt = 1;
    } else if (strcasecmp((char *)value, "integrity") == 0) {
        driver(nsd)->encrypt = 0;
    } else {
        return RS_RET_VALUE_NOT_SUPPORTED;
    }
    return RS_RET_OK;
}

/* Forward socket metadata, socket options and the TCP driver's existing
 * validation of unrelated TLS options to the object that owns the socket. */
#define TCP_METHOD(method, type)                         \
    static rsRetVal method(nsd_t *nsd, type value) {     \
        return nsd_ptcp.method(driver(nsd)->tcp, value); \
    }

TCP_METHOD(SetSock, int)
TCP_METHOD(GetSock, int *)
TCP_METHOD(GetRemoteHName, uchar **)
TCP_METHOD(GetRemotePort, int *)
TCP_METHOD(GetRemoteIP, prop_t **)
TCP_METHOD(GetRemAddr, struct sockaddr_storage **)
TCP_METHOD(SetKeepAliveIntvl, int)
TCP_METHOD(SetKeepAliveProbes, int)
TCP_METHOD(SetKeepAliveTime, int)
TCP_METHOD(SetTcpUserTimeout, int)
TCP_METHOD(SetPermitExpiredCerts, uchar *)
TCP_METHOD(SetPermPeers, permittedPeers_t *)
TCP_METHOD(SetGnutlsPriorityString, uchar *)
TCP_METHOD(SetCheckExtendedKeyUsage, int)
TCP_METHOD(SetPrioritizeSAN, int)
TCP_METHOD(SetTlsVerifyDepth, int)
TCP_METHOD(SetTlsCAFile, const uchar *)
TCP_METHOD(SetTlsCAExtraFiles, const uchar *)
TCP_METHOD(SetTlsCRLFile, const uchar *)
TCP_METHOD(SetTlsKeyFile, const uchar *)
TCP_METHOD(SetTlsCertFile, const uchar *)
TCP_METHOD(SetTlsRevocationCheck, int)
TCP_METHOD(SetRemoteSNI, uchar *)

static rsRetVal keep_alive(nsd_t *nsd) {
    return nsd_ptcp.EnableKeepAlive(driver(nsd)->tcp);
}
static rsRetVal abort_stream(nsd_t *nsd) {
    return nsd_ptcp.Abort(driver(nsd)->tcp);
}
static rsRetVal check(nsd_t *nsd) {
    return nsd_ptcp.CheckConnection(driver(nsd)->tcp);
}

BEGINobjQueryInterface(nsd_gssapi)
    CODESTARTobjQueryInterface(nsd_gssapi);
    if (pIf->ifVersion != nsdCURR_IF_VERSION) ABORT_FINALIZE(RS_RET_INTERFACE_NOT_SUPPORTED);
    pIf->Construct = construct;
    pIf->Destruct = destruct;
    pIf->Abort = abort_stream;
    pIf->Rcv = receive;
    pIf->Send = send_stream;
    pIf->Connect = connect_stream;
    pIf->Connect2 = connect_stream2;
    pIf->AcceptConnReq = accept_stream;
    pIf->LstnInit = nsd_ptcp.LstnInit;
    pIf->GetRemoteHName = GetRemoteHName;
    pIf->GetRemoteIP = GetRemoteIP;
    pIf->SetMode = mode;
    pIf->SetAuthMode = auth_mode;
    pIf->SetPermitExpiredCerts = SetPermitExpiredCerts;
    pIf->SetPermPeers = SetPermPeers;
    pIf->CheckConnection = check;
    pIf->GetSock = GetSock;
    pIf->SetSock = SetSock;
    pIf->GetRemAddr = GetRemAddr;
    pIf->EnableKeepAlive = keep_alive;
    pIf->SetKeepAliveIntvl = SetKeepAliveIntvl;
    pIf->SetKeepAliveProbes = SetKeepAliveProbes;
    pIf->SetKeepAliveTime = SetKeepAliveTime;
    pIf->SetTcpUserTimeout = SetTcpUserTimeout;
    pIf->SetGnutlsPriorityString = SetGnutlsPriorityString;
    pIf->SetCheckExtendedKeyUsage = SetCheckExtendedKeyUsage;
    pIf->SetPrioritizeSAN = SetPrioritizeSAN;
    pIf->SetTlsVerifyDepth = SetTlsVerifyDepth;
    pIf->SetTlsCAFile = SetTlsCAFile;
    pIf->SetTlsCRLFile = SetTlsCRLFile;
    pIf->SetTlsCAExtraFiles = SetTlsCAExtraFiles;
    pIf->SetTlsKeyFile = SetTlsKeyFile;
    pIf->SetTlsCertFile = SetTlsCertFile;
    pIf->GetRemotePort = GetRemotePort;
    pIf->FmtRemotePortStr = nsd_ptcp.FmtRemotePortStr;
    pIf->SetRemoteSNI = SetRemoteSNI;
    pIf->SetTlsRevocationCheck = SetTlsRevocationCheck;
    pIf->GetIoTimeoutMs = timeout_ms;
    pIf->SetGSSParameters = set_gss_parameters;
    pIf->IsGSSPlain = is_gss_plain;
finalize_it:
ENDobjQueryInterface(nsd_gssapi)

BEGINObjClassInit(nsd_gssapi, 1, OBJ_IS_LOADABLE_MODULE)
    CHKiRet(objUse(nsd_ptcp, LM_NSD_PTCP_FILENAME));
ENDObjClassInit(nsd_gssapi)
BEGINObjClassExit(nsd_gssapi, OBJ_IS_LOADABLE_MODULE)
    objRelease(nsd_ptcp, LM_NSD_PTCP_FILENAME);
ENDObjClassExit(nsd_gssapi)
BEGINmodExit
    CODESTARTmodExit;
    nsd_gssapiClassExit();
ENDmodExit
BEGINqueryEtryPt
    CODESTARTqueryEtryPt;
    CODEqueryEtryPt_STD_LIB_QUERIES;
ENDqueryEtryPt
BEGINmodInit()
    CODESTARTmodInit;
    *ipIFVersProvided = CURR_MOD_IF_VERSION;
    CHKiRet(nsd_gssapiClassInit(pModInfo));
ENDmodInit
