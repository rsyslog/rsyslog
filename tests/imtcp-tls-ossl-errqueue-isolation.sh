#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check that a TLS client which the ossl driver refuses (valid certificate,
# name not in PermittedPeer) cannot make rsyslogd close the session of a
# permitted client. The refused client leaves an error in the OpenSSL error
# queue of the thread that shuts its session down; SSL_get_error() must not
# take that error for the result of the next read on another session.
#
# The helper holds one permitted session open, lets a non-permitted peer be
# refused, and logs over the open session again. It waits for each message to
# appear in the output file before it goes on, so no step depends on timing.
# WorkerThreads="1" makes the thread that refused the peer also the one that
# reads the permitted session.
#
# Pass: the helper exits 0, all messages arrived in sequence, and rsyslogd
# reported every refusal as "peer name not authorized". Fail: rsyslogd closes
# the permitted session, which the helper reports and which loses messages.
# yaml-imtcp-tls-ossl-errqueue-isolation.sh runs the same with the YAML frontend.
. ${srcdir:=.}/diag.sh init
check_command_available python3
check_command_available openssl
export NUMMESSAGES=10
refusals=3

refused_key="$RSYSLOG_DYNNAME.refused.key"
refused_csr="$RSYSLOG_DYNNAME.refused.csr"
refused_cert="$RSYSLOG_DYNNAME.refused.pem"
openssl req -newkey rsa:2048 -nodes -keyout "$refused_key" -out "$refused_csr" \
    -subj '/CN=not-permitted.example' >/dev/null 2>&1 || error_exit 1
openssl x509 -req -in "$refused_csr" -CA "$srcdir/tls-certs/ca.pem" \
    -CAkey "$srcdir/tls-certs/ca-key.pem" -CAserial "$RSYSLOG_DYNNAME.refused.srl" \
    -CAcreateserial -out "$refused_cert" -days 1 >/dev/null 2>&1 || error_exit 1

generate_conf
add_conf '
global(	processInternalMessages="on"
	defaultNetstreamDriverCAFile="'$srcdir/tls-certs/ca.pem'"
	defaultNetstreamDriverCertFile="'$srcdir/tls-certs/cert.pem'"
	defaultNetstreamDriverKeyFile="'$srcdir/tls-certs/key.pem'"
)
'
if [ "${USE_YAML:-no}" = "yes" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
modules:
  - load: "../plugins/imtcp/.libs/imtcp"
    WorkerThreads: "1"
    StreamDriver.Name: "ossl"
    StreamDriver.Mode: "1"
    StreamDriver.AuthMode: "x509/name"
    PermittedPeer: ["rsyslog-client"]

inputs:
  - type: imtcp
    address: "127.0.0.1"
    port: "0"
    listenPortFileName: "$RSYSLOG_DYNNAME.tcpflood_port"
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
'
else
	add_conf '
module(	load="../plugins/imtcp/.libs/imtcp"
	WorkerThreads="1"
	StreamDriver.Name="ossl"
	StreamDriver.Mode="1"
	StreamDriver.AuthMode="x509/name"
	PermittedPeer=["rsyslog-client"]
	)
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")
'
fi
add_conf '
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
if $msg contains "msgnum:" then {
	action(type="omfile" template="outfmt" file="'$RSYSLOG_OUT_LOG'")
} else {
	action(type="omfile" file="'$RSYSLOG2_OUT_LOG'")
}
'
startup
assign_tcpflood_port "$RSYSLOG_DYNNAME.tcpflood_port"
python3 "$srcdir/imtcp-tls-ossl-errqueue-isolation.py" "$TCPFLOOD_PORT" \
    "$srcdir/tls-certs/ca.pem" "$srcdir/tls-certs/cert.pem" "$srcdir/tls-certs/key.pem" \
    "$refused_cert" "$refused_key" "$RSYSLOG_OUT_LOG" "$refusals" "$NUMMESSAGES"
helper_status=$?
if [ $helper_status -eq 77 ]; then
	shutdown_when_empty
	wait_shutdown
	skip_test
fi
if [ $helper_status -ne 0 ]; then
	echo "FAIL: TLS client helper exited with status $helper_status"
	cat "$RSYSLOG2_OUT_LOG"
	error_exit 1
fi
shutdown_when_empty
wait_shutdown
seq_check
content_count_check "peer name not authorized" "$refusals" "$RSYSLOG2_OUT_LOG"
exit_test
