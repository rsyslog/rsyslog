#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released  under ASL 2.0
# The receiver must log the rejection. tcpflood can finish before the sender
# reads its input. Wait for the receiver output and check the same diagnostic
# again after both daemons exit cleanly.
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=1
# uncomment for debugging support:
#export RSYSLOG_DEBUG="debug nostdout noprintmutexaction"
#export RSYSLOG_DEBUGLOG="log"
generate_conf
add_conf '
global( defaultNetstreamDriverCAFile="'$srcdir/testsuites/x.509/ca.pem'"
	defaultNetstreamDriverCertFile="'$srcdir/tls-certs/cert.pem'"
	defaultNetstreamDriverKeyFile="'$srcdir/tls-certs/key.pem'"
)

module( load="../plugins/imtcp/.libs/imtcp"
	StreamDriver.Name="mbedtls"
	StreamDriver.Mode="1"
	StreamDriver.AuthMode="x509/name"
	PermittedPeer="rsyslog client"
	gnutlspriorityString="TLS-ECDHE-RSA-WITH-AES-256-GCM-SHA384")
# then SENDER sends to this port (not tcpflood!)
input(	type="imtcp" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.rcvr_port" )

action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
startup
assign_file_content PORT_RCVR "$RSYSLOG_DYNNAME.rcvr_port"
#export RSYSLOG_DEBUGLOG="log2"
#valgrind="valgrind"
generate_conf 2
add_conf '
global( defaultNetstreamDriverCAFile="'$srcdir/tls-certs/ca.pem'"
	defaultNetstreamDriverCertFile="'$srcdir/testsuites/x.509/client-cert.pem'"
	defaultNetstreamDriverKeyFile="'$srcdir/testsuites/x.509/client-key.pem'"
)

# Note: no TLS for the listener, this is for tcpflood!
module( load="../plugins/imtcp/.libs/imtcp")
input( type="imtcp" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")

# set up the action
action( type="omfwd"
	protocol="tcp"
	target="127.0.0.1"
	port="'$PORT_RCVR'"
	StreamDriver="mbedtls"
	StreamDriverMode="1"
	StreamDriverAuthMode="x509/name"
	StreamDriverPermittedPeers="testbench.rsyslog.com"
	gnutlspriorityString="TLS-ECDHE-ECDSA-WITH-CAMELLIA-256-CBC-SHA384,TLS-ECDHE-ECDSA-WITH-CAMELLIA-256-GCM-SHA384")
' 2
startup 2

tcpflood -m$NUMMESSAGES -i1
receiver_error="\(no ciphersuites in common\|The handshake negotiation failed\)"
# Flush pending internal messages. An idle queue alone can precede the error.
wait_queueempty
wait_content "$receiver_error"

shutdown_when_empty 2
wait_shutdown 2
shutdown_when_empty
wait_shutdown
content_check --regex "$receiver_error"
exit_test
