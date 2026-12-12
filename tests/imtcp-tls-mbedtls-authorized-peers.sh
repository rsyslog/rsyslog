#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# Two mbedTLS listeners authorize real CA-signed client certificates. The pin
# listener must distinguish certificates that have the same key. The strict
# name listener accepts a matching CN only if the certificate has no SAN.
# Wait for each refusal before sending the valid control to that same listener.
# Only the two authorized message numbers may appear in the receiver output.
. "${srcdir:=.}/diag.sh" init
export NUMMESSAGES=2
fixtures="$srcdir/testsuites/x.509"
certs="$srcdir/tls-certs"
cat "$fixtures/ca.pem" "$certs/ca.pem" > "$RSYSLOG_DYNNAME.ca.pem" || error_exit 1

generate_conf
add_conf '
global(processInternalMessages="on"
    defaultNetstreamDriverCAFile="'$RSYSLOG_DYNNAME'.ca.pem"
    defaultNetstreamDriverCertFile="'$certs'/cert.pem"
    defaultNetstreamDriverKeyFile="'$certs'/key.pem")
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port"
    StreamDriver.Name="mbedtls" StreamDriver.Mode="1" StreamDriver.AuthMode="x509/fingerprint"
    PermittedPeer="SHA256:DE:1F:C1:83:97:BA:43:F6:52:C7:D4:C3:EF:06:A0:2C:77:BE:E3:F3:7F:CD:C7:AC:DE:F4:60:EE:60:2C:4B:19")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.name_port"
    StreamDriver.Name="mbedtls" StreamDriver.Mode="1" StreamDriver.AuthMode="x509/name"
    StreamDriver.PrioritizeSAN="on" PermittedPeer=["rsyslog-client", "rsyslog client"])
template(name="sequence" type="string" string="%msg:F,58:2%\n")
:syslogtag, contains, "rsyslogd" action(type="omfile" file="'$RSYSLOG_DYNNAME'.diagnostics")
:msg, contains, "msgnum:" action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="sequence")
'
startup
assign_tcpflood_port2 "$RSYSLOG_DYNNAME.name_port"
tls=(-Ttls -x "$certs/ca.pem" -m1)

tcpflood --check-only "${tls[@]}" -i10 -Z "$fixtures/client-cert-new.pem" -z "$fixtures/client-key.pem"
wait_content 'peer fingerprint .* unknown' "$RSYSLOG_DYNNAME.diagnostics"
tcpflood "${tls[@]}" -i0 -Z "$fixtures/client-cert.pem" -z "$fixtures/client-key.pem"
wait_file_lines --abort-on-oversize "$RSYSLOG_OUT_LOG" 1

tcpflood --check-only "${tls[@]}" -p "$TCPFLOOD_PORT2" -i11 -Z "$certs/cert.pem" -z "$certs/key.pem"
wait_content 'peer name not authorized' "$RSYSLOG_DYNNAME.diagnostics"
tcpflood "${tls[@]}" -p "$TCPFLOOD_PORT2" -i1 -Z "$fixtures/client-cert.pem" -z "$fixtures/client-key.pem"
wait_file_lines --abort-on-oversize "$RSYSLOG_OUT_LOG" 2
shutdown_when_empty
wait_shutdown
seq_check
exit_test
