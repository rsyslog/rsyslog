#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Developed by Adiscon GmbH for the rsyslog testbench.
# Licensed under the Apache License, Version 2.0. See COPYING.ASL20.
#
# Negative case for the mbedTLS stream driver in x509/certvalid mode: imtcp is
# configured with a CA that did not sign the client certificate, so the TLS
# handshake must fail. Oracle: rsyslog logs "X509 - Certificate verification
# failed" (content_check after a clean shutdown, so the message is already
# flushed); tcpflood runs with --check-only because no message may be
# delivered. No timing assumptions.
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=3
export QUEUE_EMPTY_CHECK_FUNC=wait_file_lines
tls_dir="$srcdir/tls-certs"
wrong_ca="$srcdir/testsuites/x.509/ca.pem"   # not the issuer of cert.pem

generate_conf
add_conf '
global(defaultNetstreamDriverCAFile="'$wrong_ca'"
       defaultNetstreamDriverCertFile="'$tls_dir'/cert.pem"
       defaultNetstreamDriverKeyFile="'$tls_dir'/key.pem")

module(load="../plugins/imtcp/.libs/imtcp" StreamDriver.Name="mbedtls"
       StreamDriver.Mode="1" StreamDriver.AuthMode="x509/certvalid")
input(type="imtcp" address="127.0.0.1" port="0"
      listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")

action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
startup
tcpflood --check-only -p'$TCPFLOOD_PORT' -m$NUMMESSAGES -Ttls -x$tls_dir/ca.pem -Z$tls_dir/cert.pem -z$tls_dir/key.pem
shutdown_when_empty
wait_shutdown
content_check "X509 - Certificate verification failed"
exit_test
