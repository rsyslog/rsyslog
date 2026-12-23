#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# Mode 0 delegates transport to TCP. The sender and receiver have an existing
# CA file whose contents cannot be parsed as a certificate. Exact receipt of
# the whole sequence proves plaintext forwarding does not consume TLS credentials.
. "${srcdir:=.}/diag.sh" init
export NUMMESSAGES=4

generate_conf
add_conf '
global(defaultNetstreamDriverCAFile="'$srcdir'/tls-certs/ca-fail.pem")
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port"
    StreamDriver.Name="mbedtls" StreamDriver.Mode="0")
template(name="sequence" type="string" string="%msg:F,58:2%\n")
:msg, contains, "msgnum:" action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="sequence")
'
startup
receiver_port=$TCPFLOOD_PORT

generate_conf 2
add_conf '
:msg, contains, "msgnum:" action(type="omfwd" protocol="tcp" target="127.0.0.1" port="'$receiver_port'"
    StreamDriver="mbedtls" StreamDriverMode="0" streamDriver.CAFile="'$srcdir'/tls-certs/ca-fail.pem")
' 2
startup 2
injectmsg2
wait_file_lines
shutdown_when_empty 2
wait_shutdown 2
shutdown_when_empty
wait_shutdown
seq_check
exit_test
