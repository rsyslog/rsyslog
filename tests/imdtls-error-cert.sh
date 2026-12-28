#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# added 2018-11-07 by Rainer Gerhards
# This file is part of the rsyslog project, released under ASL 2.0
# Verify that imdtls reports TLS object load errors during startup. This
# fixture intentionally pairs an invalid private key file with a certificate
# path so startup fails before any listener becomes functional. No traffic is
# sent; the configured rsyslog diagnostics are the pass/fail oracle.
# The diagnostics are written asynchronously after startup, so the test
# waits, bounded by the testbench timeout, until both expected messages
# are in the output file, and checks them again after shutdown.
. ${srcdir:=.}/diag.sh init
generate_conf

add_conf '
global(	defaultNetstreamDriverCAFile="'$srcdir/tls-certs/ca.pem'"
	defaultNetstreamDriverCertFile="'$srcdir/tls-certs/cert-fail.pem'"
	defaultNetstreamDriverKeyFile="'$srcdir/tls-certs/cert.pem'"
)

module(	load="../plugins/imdtls/.libs/imdtls" )
input(	type="imdtls"
	port="0")

action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
# note: we do not need to generate any messages, config error occurs on startup
startup

wait_content "Error: Key could not be accessed"
wait_content "OpenSSL Error Stack:"
shutdown_when_empty
wait_shutdown
content_check "Error: Key could not be accessed"
content_check "OpenSSL Error Stack:"
exit_test
