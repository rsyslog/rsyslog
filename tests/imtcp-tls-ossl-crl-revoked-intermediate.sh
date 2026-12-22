#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Intent: with the ossl driver and a CRL file, a client certificate issued
# by an intermediate CA that the root CA has revoked must be refused.
# The driver used to check the CRL for the leaf only, so a certificate
# signed with the key of a revoked intermediate CA was accepted.
#
# Setup: root CA -> intermediate CA -> client certificate. The root CRL
# revokes the intermediate CA; the intermediate CRL revokes nothing. Both
# CRLs are in the CRLFile. The client sends with the full chain.
# Oracle: no message reaches the output file (omfile creates it only on
# the first accepted message), and rsyslogd logs "REVOKED at depth: 1" to a
# separate omfile (control: the refusal is caused by the revoked intermediate). The 3 s wait lets the
# rejected handshake finish before shutdown. tcpflood runs with --check-only
# because it may or may not notice the refusal before it has sent its message.
# yaml-imtcp-tls-ossl-crl-revoked-intermediate.sh runs the same scenario with
# the listener configured in YAML (USE_YAML=yes).
# added 2026-12-13 by rgerhards
. ${srcdir:=.}/diag.sh init
command -v openssl >/dev/null || skip_test "openssl CLI missing"

P="$RSYSLOG_DYNNAME.pki"
mkdir -p "$P"
cat > "$P/ext.cnf" <<EOC
[ca_ext]
basicConstraints=critical,CA:TRUE
keyUsage=critical,keyCertSign,cRLSign
[leaf_ext]
basicConstraints=CA:FALSE
extendedKeyUsage=clientAuth,serverAuth
subjectAltName=DNS:client.example.net
EOC
mkca() { # name
	: > "$P/$1.index"
	cat > "$P/$1.cnf" <<EOC
[ca]
default_ca = c
[c]
database = $P/$1.index
certificate = $P/$1.pem
private_key = $P/$1.key
default_md = sha256
default_crl_days = 7
EOC
}
# not "req -x509 -addext": OpenSSL 1.1.1 would add to the default extensions and
# write basicConstraints twice, which makes the root CA invalid
openssl req -new -newkey rsa:2048 -nodes -subj "/CN=Test Root" \
	-keyout "$P/root.key" -out "$P/root.csr" 2>/dev/null || error_exit 1
openssl x509 -req -in "$P/root.csr" -signkey "$P/root.key" -set_serial 1 -days 2 \
	-extfile "$P/ext.cnf" -extensions ca_ext -out "$P/root.pem" 2>/dev/null || error_exit 1
openssl req -new -newkey rsa:2048 -nodes -subj "/CN=Test Department CA" \
	-keyout "$P/dept.key" -out "$P/dept.csr" 2>/dev/null || error_exit 1
openssl x509 -req -in "$P/dept.csr" -CA "$P/root.pem" -CAkey "$P/root.key" -set_serial 2 -days 2 \
	-extfile "$P/ext.cnf" -extensions ca_ext -out "$P/dept.pem" 2>/dev/null || error_exit 1
openssl req -new -newkey rsa:2048 -nodes -subj "/CN=client.example.net" \
	-keyout "$P/client.key" -out "$P/client.csr" 2>/dev/null || error_exit 1
openssl x509 -req -in "$P/client.csr" -CA "$P/dept.pem" -CAkey "$P/dept.key" -set_serial 3 -days 2 \
	-extfile "$P/ext.cnf" -extensions leaf_ext -out "$P/client.pem" 2>/dev/null || error_exit 1
cat "$P/client.pem" "$P/dept.pem" > "$P/client-chain.pem"
mkca root
mkca dept
openssl ca -config "$P/root.cnf" -revoke "$P/dept.pem" 2>/dev/null || error_exit 1
openssl ca -config "$P/root.cnf" -gencrl -out "$P/root.crl" 2>/dev/null || error_exit 1
openssl ca -config "$P/dept.cnf" -gencrl -out "$P/dept.crl" 2>/dev/null || error_exit 1
cat "$P/root.crl" "$P/dept.crl" > "$P/crls.pem"

generate_conf
add_conf '
global(processInternalMessages="on")
:syslogtag, contains, "rsyslogd" action(type="omfile" file="'$RSYSLOG_DYNNAME'.internal.log")
'
if [ "${USE_YAML:-no}" = "yes" ]; then
	add_conf '
include(file="'${TESTCONF_NM}'.yaml")
:msg, contains, "msgnum:" action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
	add_yaml_conf 'modules:'
	add_yaml_conf '  - load: "../plugins/imtcp/.libs/imtcp"'
	add_yaml_conf ''
	add_yaml_conf 'inputs:'
	add_yaml_conf '  - type: imtcp'
	add_yaml_conf '    address: "127.0.0.1"'
	add_yaml_conf '    port: "0"'
	add_yaml_conf "    listenPortFileName: \"${RSYSLOG_DYNNAME}.tcpflood_port\""
	add_yaml_conf '    streamDriver.name: "ossl"'
	add_yaml_conf '    streamDriver.mode: "1"'
	add_yaml_conf '    streamDriver.authMode: "x509/certvalid"'
	add_yaml_conf "    streamDriver.CAFile: \"$P/root.pem\""
	add_yaml_conf "    streamDriver.CRLFile: \"$P/crls.pem\""
	add_yaml_conf "    streamDriver.certFile: \"$srcdir/tls-certs/cert.pem\""
	add_yaml_conf "    streamDriver.keyFile: \"$srcdir/tls-certs/key.pem\""
else
	add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port"
	streamDriver.name="ossl" streamDriver.mode="1" streamDriver.authMode="x509/certvalid"
	streamDriver.CAFile="'$P'/root.pem" streamDriver.CRLFile="'$P'/crls.pem"
	streamDriver.certFile="'$srcdir'/tls-certs/cert.pem" streamDriver.keyFile="'$srcdir'/tls-certs/key.pem")
:msg, contains, "msgnum:" action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
fi
startup
# startup finds the port file only in a RainerScript config
assign_tcpflood_port "$RSYSLOG_DYNNAME.tcpflood_port"
tcpflood --check-only -p$TCPFLOOD_PORT -m1 -Ttls -x"$srcdir/tls-certs/ca.pem" -Z"$P/client-chain.pem" -z"$P/client.key" >/dev/null 2>&1
$TESTTOOL_DIR/msleep 3000
shutdown_when_empty
wait_shutdown
if [ -s "$RSYSLOG_OUT_LOG" ]; then
	echo "FAIL: certificate issued by a revoked intermediate CA was accepted"
	cat "$RSYSLOG_OUT_LOG"
	error_exit 1
fi
# control: the refusal must come from the revoked intermediate, not from
# a broken PKI or handshake
content_check "REVOKED at depth: 1" "$RSYSLOG_DYNNAME.internal.log"
rm -rf "$P"
exit_test
