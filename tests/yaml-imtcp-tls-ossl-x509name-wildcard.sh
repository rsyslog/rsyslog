#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
# YAML opt-in parity: a permitted TLS peer delivers all messages and logs one success entry.
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=10
generate_conf
add_conf '
include(file="'${TESTCONF_NM}'.yaml")

if $msg contains "nsd_ossl: TLS connection successfully established" then
    action(type="omfile" file="'$RSYSLOG_DYNNAME'.tls-established")

template(name="outfmt" type="string" string="%msg:F,58:2%\n")
:msg, contains, "msgnum:" action(	type="omfile"
					template="outfmt"
					file=`echo $RSYSLOG_OUT_LOG`)
'
add_yaml_conf '
global:
  tls.reportNewConnections: "on"
  defaultNetstreamDriverCAFile: "'$srcdir'/tls-certs/ca.pem"
  defaultNetstreamDriverCertFile: "'$srcdir'/tls-certs/cert.pem"
  defaultNetstreamDriverKeyFile: "'$srcdir'/tls-certs/key.pem"
modules:
  - load: "../plugins/imtcp/.libs/imtcp"
    StreamDriver.Name: ossl
    StreamDriver.Mode: "1"
    StreamDriver.AuthMode: x509/name
    PermittedPeer: ["*.rsyslog.com"]
inputs:
  - type: imtcp
    address: "127.0.0.1"
    port: "0"
    listenPortFileName: "'$RSYSLOG_DYNNAME'.tcpflood_port"
'
startup
assign_tcpflood_port "$RSYSLOG_DYNNAME.tcpflood_port"
tcpflood -m$NUMMESSAGES -Ttls -x$srcdir/tls-certs/ca.pem -Z$srcdir/tls-certs/cert.pem -z$srcdir/tls-certs/key.pem
wait_file_lines
shutdown_when_empty
wait_shutdown
seq_check
content_count_check "nsd_ossl: TLS connection successfully established" 1 "$RSYSLOG_DYNNAME.tls-established"
exit_test
