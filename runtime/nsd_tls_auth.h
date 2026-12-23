/* SPDX-License-Identifier: Apache-2.0 */
/* Shared stream TLS authentication options and comparison of validated peer names.
 *
 * Copyright 2026 Rainer Gerhards and Adiscon GmbH.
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
#ifndef RSYSLOG_NSD_TLS_AUTH_H
#define RSYSLOG_NSD_TLS_AUTH_H

#include <stddef.h>
#include <string.h>
#include <strings.h>

#include "rsyslog.h"
#include "net.h"

enum nsd_tls_auth { NSD_TLS_AUTH_NAME, NSD_TLS_AUTH_PIN, NSD_TLS_AUTH_CHAIN, NSD_TLS_AUTH_ANON, NSD_TLS_AUTH_UNKNOWN };

static inline enum nsd_tls_auth nsd_tls_parse_auth(const char *text) {
    static const char *const names[] = {
        [NSD_TLS_AUTH_NAME] = "x509/name",
        [NSD_TLS_AUTH_PIN] = "x509/fingerprint",
        [NSD_TLS_AUTH_CHAIN] = "x509/certvalid",
        [NSD_TLS_AUTH_ANON] = "anon",
    };
    if (text == NULL) return NSD_TLS_AUTH_NAME;
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        if (strcasecmp(text, names[i]) == 0) return (enum nsd_tls_auth)i;
    }
    return NSD_TLS_AUTH_UNKNOWN;
}

/* The backend supplies one complete, NUL-terminated identity after handling
 * its library's SAN/CN types, byte lengths and precedence rules. */
static inline rsRetVal nsd_tls_match_name(
    const net_if_t *network, permittedPeers_t *allowed, const uchar *destination, const uchar *identity, int *matched) {
    if (allowed == NULL) {
        *matched = destination != NULL && strcmp((const char *)destination, (const char *)identity) == 0;
        return RS_RET_OK;
    }
    for (permittedPeers_t *entry = allowed; entry != NULL; entry = entry->pNext) {
        const rsRetVal status = network->PermittedPeerWildcardMatch(entry, identity, matched);
        if (status != RS_RET_OK || *matched) return status;
    }
    return RS_RET_OK;
}

#endif
