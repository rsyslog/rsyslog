/* SPDX-License-Identifier: Apache-2.0 */

/* An implementation of the nsd interface for Mbed TLS.
 *
 * Copyright 2008-2021 Adiscon GmbH.
 * Copyright (C) 2023 CS Group.
 *
 * This file is part of the rsyslog runtime library.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *		 http://www.apache.org/licenses/LICENSE-2.0
 *		 -or-
 *		 see COPYING.ASL20 in the source distribution
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#ifndef INCLUDED_NSD_MBEDTLS_H
#define INCLUDED_NSD_MBEDTLS_H

#include <mbedtls/net_sockets.h>
#include <mbedtls/version.h>
#if MBEDTLS_VERSION_MAJOR < 4
    #include <mbedtls/entropy.h>
    #include <mbedtls/ctr_drbg.h>
#endif
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>

#include "nsd.h"

typedef nsd_if_t nsd_mbedtls_if_t; /* we just *implement* this interface */

/* the nsd_mbedtls object */
struct nsd_mbedtls_s {
    BEGINobjInstance
        ; /* Data to implement generic object - MUST be the first data element! */
        nsd_t *pTcp; /**< our aggregated nsd_ptcp data */
        uchar *pszConnectHost; /**< hostname used for connect - may be used to
                     authenticate peer if no other name given */
        const uchar *pszCAFile;
        const uchar *pszCRLFile;
        const uchar *pszKeyFile;
        const uchar *pszCertFile;
        int iMode; /* 0 - plain tcp, 1 - TLS */
        enum {
            MBED_STREAM_NEW,
            MBED_STREAM_PLAIN,
            MBED_STREAM_PENDING_SERVER,
            MBED_STREAM_HANDSHAKE,
            MBED_STREAM_AUTHORIZED,
            MBED_STREAM_PEER_CLOSED,
            MBED_STREAM_CLOSED
        } state;
        int nonblockingIo; /* Also keep final close_notify from blocking destruction. */
        enum {
            MBEDTLS_AUTH_CERTNAME = 0,
            MBEDTLS_AUTH_CERTFINGERPRINT = 1,
            MBEDTLS_AUTH_CERTVALID = 2,
            MBEDTLS_AUTH_CERTANON = 3
        } authMode;
        enum {
            MBEDTLS_EXPIRED_PERMIT = 0,
            MBEDTLS_EXPIRED_DENY = 1,
            MBEDTLS_EXPIRED_WARN = 2,
        } permitExpiredCerts;
        enum { MBEDTLS_NONE = 0, MBEDTLS_PURPOSE = 1 } dataTypeCheck;
        int peerLeafSeen; /* The verification callback received this session's end-entity certificate. */
        int DrvrVerifyDepth; /* Verify Depth for certificate chains */
        permittedPeers_t *pPermPeers; /* permitted peers */
        int *anzCipherSuites; /* array of cipher suites (IANA ids) in decreasing priority order (0-terminated) */
        int bSANpriority; /* if true, we do stricter checking (if any SAN present we do not check CN) */
        int sock;

#if MBEDTLS_VERSION_MAJOR < 4
        mbedtls_entropy_context entropy;
        mbedtls_ctr_drbg_context ctr_drbg;
#endif
        mbedtls_ssl_context ssl;
        mbedtls_ssl_config conf;
        mbedtls_x509_crt cacert;
        mbedtls_x509_crl crl;
        mbedtls_pk_context pkey;
        mbedtls_x509_crt srvcert;
};

/* interface is defined in nsd.h, we just implement it! */
#define nsd_mbedtlsCURR_IF_VERSION nsdCURR_IF_VERSION

/* prototypes */
PROTOTYPEObjFull(nsd_mbedtls);

/* the name of our library binary */
#define LM_NSD_MBEDTLS_FILENAME "lmnsd_mbedtls"

#endif /* #ifndef INCLUDED_NSD_MBEDTLS_H */
