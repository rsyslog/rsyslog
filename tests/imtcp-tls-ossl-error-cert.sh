#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# added 2018-11-07 by Rainer Gerhards
# This file is part of the rsyslog project, released under ASL 2.0
# Verify that imtcp with the ossl driver reports a certificate load error
# during startup. The configured certificate file is not a usable
# certificate. No traffic is sent; the oracle is that the output file
# holds "Error: Certificate file could not be accessed" and
# "OpenSSL Error Stack:".
# The diagnostics are written asynchronously after startup, so the test
# waits, bounded by the testbench timeout, until both messages are in
# the output file, and checks them again after shutdown.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
global(	defaultNetstreamDriverCAFile="'$srcdir/tls-certs/ca.pem'"
	defaultNetstreamDriverCertFile="'$srcdir/tls-certs/cert-fail.pem'"
	defaultNetstreamDriverKeyFile="'$srcdir/tls-certs/key.pem'"
)

module(load="../plugins/imtcp/.libs/imtcp" StreamDriver.Name="ossl" StreamDriver.Mode="1")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")

action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
# note: we do not need to generate any messages, config error occurs on startup
startup
wait_content "Error: Certificate file could not be accessed"
wait_content "OpenSSL Error Stack:"
shutdown_when_empty
wait_shutdown
content_check "Error: Certificate file could not be accessed"
content_check "OpenSSL Error Stack:"
exit_test
