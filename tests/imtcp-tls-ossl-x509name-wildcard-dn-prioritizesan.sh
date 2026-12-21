#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Intent: with the OpenSSL driver, x509/name and StreamDriver.PrioritizeSAN="on",
# a certificate that has a DNS SAN is identified by its SANs only. The CN must
# not be used, and neither may the subject DN string. A certificate with
# CN=www.example.net but SAN DNS:other.example.org must therefore be refused
# for the wildcard permitted peer "*.example.net".
# Oracle: the refused client's record (msgnum 0) never appears; the control
# client whose SAN matches (msgnum 1) is delivered after it, which shows the
# listener works. wait_file_lines waits for the control record only.
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=1
mkcert() { # $1: name, $2: subject, $3: subjectAltName
	printf 'subjectAltName=%s\n' "$3" > "$RSYSLOG_DYNNAME.$1.ext"
	openssl req -newkey rsa:2048 -nodes -keyout "$RSYSLOG_DYNNAME.$1.key" \
		-out "$RSYSLOG_DYNNAME.$1.csr" -subj "$2" >/dev/null 2>&1 &&
	openssl x509 -req -in "$RSYSLOG_DYNNAME.$1.csr" -CA "$srcdir/tls-certs/ca.pem" \
		-CAkey "$srcdir/tls-certs/ca-key.pem" -CAserial "$RSYSLOG_DYNNAME.srl" \
		-CAcreateserial -extfile "$RSYSLOG_DYNNAME.$1.ext" \
		-out "$RSYSLOG_DYNNAME.$1.pem" -days 1 >/dev/null 2>&1 ||
	error_exit 1 "could not create test certificate $1"
}
mkcert cn '/CN=www.example.net' 'DNS:other.example.org'
mkcert ok '/CN=client.example.net' 'DNS:client.example.net'
generate_conf
add_conf '
global(	defaultNetstreamDriverCAFile="'$srcdir/tls-certs/ca.pem'"
	defaultNetstreamDriverCertFile="'$srcdir/tls-certs/cert.pem'"
	defaultNetstreamDriverKeyFile="'$srcdir/tls-certs/key.pem'")
module(	load="../plugins/imtcp/.libs/imtcp"
	StreamDriver.Name="ossl"
	StreamDriver.Mode="1"
	StreamDriver.AuthMode="x509/name"
	StreamDriver.PrioritizeSAN="on"
	PermittedPeer=["*.example.net"])
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
:msg, contains, "msgnum:" action(type="omfile" template="outfmt" file="'$RSYSLOG_OUT_LOG'")
'
startup
tcpflood --check-only -m1 -i0 -Ttls -x$srcdir/tls-certs/ca.pem -Z$RSYSLOG_DYNNAME.cn.pem -z$RSYSLOG_DYNNAME.cn.key
tcpflood -m1 -i1 -Ttls -x$srcdir/tls-certs/ca.pem -Z$RSYSLOG_DYNNAME.ok.pem -z$RSYSLOG_DYNNAME.ok.key
wait_file_lines "$RSYSLOG_OUT_LOG" 1
shutdown_when_empty
wait_shutdown
export EXPECTED='00000001'
cmp_exact
exit_test
