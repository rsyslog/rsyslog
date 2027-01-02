/* relp_authmode.h
 * Shared tls.authmode checks for imrelp and omrelp.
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
#ifndef INCLUDED_RELP_AUTHMODE_H
#define INCLUDED_RELP_AUTHMODE_H

#include <stdio.h>
#include <strings.h>
#include "rsyslog.h"
#include "rsconf.h"
#include "errmsg.h"
#include "glbl.h"

#define RELP_ANON_FAQ "https://docs.rsyslog.com/doc/faq/tls_anon_auth_mitm.html"

/* what the administrator can do, for the messages below */
#define RELP_AUTHMODE_SOLUTIONS                                                                                \
    "To solve this, do one of the following: (1) recommended: set tls.authmode=\"name\", tls.cacert to the "   \
    "file of your CA and tls.permittedpeer to the name in the certificate of the peer; (2) simpler, accepts "  \
    "every peer with a certificate of your CA: set tls.authmode=\"certvalid\" and tls.cacert; (3) if it does " \
    "not matter who the peer is: set tls.authmode=\"anon\", which is not recommended (see " RELP_ANON_FAQ ")"

static inline int relpAuthModeIsAnon(const uchar *const authmode) {
    return authmode != NULL && !strcasecmp((const char *)authmode, "anon");
}

/* librelp has no name for its unauthenticated mode, it uses that mode when no
 * mode is set. Translate our explicit "anon" accordingly.
 */
static inline char *relpAuthModeForLibrelp(uchar *const authmode) {
    return relpAuthModeIsAnon(authmode) ? NULL : (char *)authmode;
}

/* Check the authentication mode of a RELP object that has TLS enabled.
 *
 * Without tls.authmode, librelp may accept a peer that presents no certificate
 * at all, even if tls.cacert is configured. This cannot be seen from the
 * configuration, so it is refused with compatibility.defaults.secure="strict"
 * and reported in warn mode. An explicit "anon" is the user's decision: it
 * stays permitted in strict mode and is only reported in warn mode.
 *
 * who - describes the object, e.g. omrelp action (target "host", port "2514")
 * returns RS_RET_OK or RS_RET_PARAM_ERROR (strict mode, mode not set)
 *
 * Not declared inline: because of the message buffer, compilers may refuse to
 * inline it, which is an error with -Winline -Werror.
 */
static rsRetVal relpCheckAuthMode(rsconf_t *const cnf, const char *const who, const uchar *const authmode) {
    char msg[1536];

    if (authmode == NULL) {
        if (cnf != NULL && cnf->globals.compatDefaultsSecure == COMPAT_DEFAULTS_SECURE_STRICT) {
            LogError(0, RS_RET_PARAM_ERROR,
                     "%s: tls=\"on\" without tls.authmode. The peer is not reliably authenticated, even if "
                     "tls.cacert is set, so somebody else can pose as the peer. This configuration is refused "
                     "because of global(compatibility.defaults.secure=\"strict\"). " RELP_AUTHMODE_SOLUTIONS,
                     who);
            return RS_RET_PARAM_ERROR;
        }
        /* strict may still follow in the configuration, glblDoneLoadCnf() checks this */
        if (cnf != NULL) cnf->globals.bStrictWouldReject = 1;
        snprintf(msg, sizeof(msg),
                 "%s: tls=\"on\" without tls.authmode. The peer is not reliably authenticated, even if tls.cacert "
                 "is set, so somebody else can pose as the peer. This is accepted for compatibility, but strict mode "
                 "refuses it. " RELP_AUTHMODE_SOLUTIONS,
                 who);
        glblWarnIfInsecureDefault(cnf, msg);
    } else if (relpAuthModeIsAnon(authmode)) {
        snprintf(msg, sizeof(msg),
                 "%s uses tls.authmode=\"anon\"; peer identity is not authenticated, so MITM is possible "
                 "(see " RELP_ANON_FAQ ")",
                 who);
        glblWarnIfInsecureDefault(cnf, msg);
    }
    return RS_RET_OK;
}

#endif /* #ifndef INCLUDED_RELP_AUTHMODE_H */
