/* SPDX-License-Identifier: Apache-2.0 */
/* Configuration and certificate policy for the Mbed TLS netstream driver. */
#ifndef RSYSLOG_NSD_MBEDTLS_POLICY_H
#define RSYSLOG_NSD_MBEDTLS_POLICY_H

#include "rsyslog.h"
#include "syslogd-types.h"
#include "obj.h"
#include "glbl.h"
#include "net.h"
#include "nsd_mbedtls.h"

void mbed_policy_register(nsd_if_t *iface);
rsRetVal mbed_policy_inherit(nsd_mbedtls_t *child, const nsd_mbedtls_t *listener);
rsRetVal mbed_policy_configure(nsd_mbedtls_t *stream, const glbl_if_t *globals);
rsRetVal mbed_policy_check_authorized(nsd_mbedtls_t *stream);

/* The module owns a reference to this interface for the lifetime of every session. */
const net_if_t *mbed_policy_net(void);

#endif
