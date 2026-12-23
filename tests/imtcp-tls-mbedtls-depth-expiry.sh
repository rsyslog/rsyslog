#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# Present the same valid chain to listeners with maximum depths two and three.
# The root is at depth three. Wait for refusal on the first listener, then
# require delivery on the second. Its expiry policy must also deliver a message
# from the existing expired fixture and emit a caller-visible warning.
. "${srcdir:=.}/diag.sh" init
check_command_available openssl
export NUMMESSAGES=2
fixtures="$srcdir/testsuites/x.509"
chain="$RSYSLOG_DYNNAME.chain"
mkdir "$chain" || error_exit 1
cat > "$chain/extensions" <<'EXT'
[issuer]
basicConstraints=critical,CA:TRUE
keyUsage=critical,keyCertSign,cRLSign
[client]
basicConstraints=critical,CA:FALSE
keyUsage=critical,digitalSignature,keyEncipherment
extendedKeyUsage=clientAuth
EXT

# Reuse three distinct test keys. Fix serials explicitly to avoid writing CA
# serial files alongside source fixtures in a read-only or VPATH source tree.
issue_certificate() {
    local name=$1 key=$2 ca=$3 signer=$4 profile=$5 serial=$6
    openssl req -new -key "$key" -subj "/CN=$name" -out "$chain/$name.csr" || error_exit 1
    openssl x509 -req -in "$chain/$name.csr" -CA "$ca" -CAkey "$signer" -set_serial "$serial" \
        -extfile "$chain/extensions" -extensions "$profile" -sha256 -days 2 -out "$chain/$name.pem" || error_exit 1
}
issue_certificate upper "$fixtures/machine-key.pem" "$fixtures/ca.pem" "$fixtures/ca-key.pem" issuer 50
issue_certificate lower "$fixtures/client-key.pem" "$chain/upper.pem" "$fixtures/machine-key.pem" issuer 51
issue_certificate endpoint "$srcdir/tls-certs/key.pem" "$chain/lower.pem" "$fixtures/client-key.pem" client 52
cat "$chain/endpoint.pem" "$chain/lower.pem" "$chain/upper.pem" > "$chain/client-chain.pem" || error_exit 1

generate_conf
if [[ ${MBEDTLS_DEPTH_CONFIG:-} == yaml ]]; then
    sed -e "s|@FIXTURES@|$fixtures|g" -e "s|@DYNNAME@|$RSYSLOG_DYNNAME|g" \
        "$srcdir/testsuites/yaml-imtcp-tls-mbedtls-depth-expiry.yaml" > "$TESTCONF_NM.yaml" || error_exit 1
    add_conf "include(file=\"$TESTCONF_NM.yaml\")"
else
    add_conf '
global(processInternalMessages="on" defaultNetstreamDriverCAFile="'$fixtures'/ca.pem"
    defaultNetstreamDriverCertFile="'$fixtures'/machine-cert.pem" defaultNetstreamDriverKeyFile="'$fixtures'/machine-key.pem")
module(load="../plugins/imtcp/.libs/imtcp" StreamDriver.Name="mbedtls" StreamDriver.Mode="1" StreamDriver.AuthMode="x509/certvalid")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port" StreamDriver.TlsVerifyDepth="2")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.depth3"
    StreamDriver.TlsVerifyDepth="3" StreamDriver.PermitExpiredCerts="warn")
'
fi
add_conf '
template(name="sequence" type="string" string="%msg:F,58:2%\n")
if $syslogtag contains "rsyslogd" then {
    action(type="omfile" file="'$RSYSLOG_DYNNAME'.diagnostics")
    if $syslogseverity == 4 and $msg contains "expired" then action(type="omfile" file="'$RSYSLOG_DYNNAME'.warnings")
}
:msg, contains, "msgnum:" action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="sequence")
'
startup
assign_tcpflood_port "$RSYSLOG_DYNNAME.tcpflood_port"
assign_tcpflood_port2 "$RSYSLOG_DYNNAME.depth3"
chain_args=(-Ttls -x "$fixtures/ca.pem" -Z "$chain/client-chain.pem" -z "$srcdir/tls-certs/key.pem" -m1)
tcpflood --check-only "${chain_args[@]}" -i10
wait_content 'X509 -' "$RSYSLOG_DYNNAME.diagnostics"
tcpflood "${chain_args[@]}" -p "$TCPFLOOD_PORT2" -i0
wait_file_lines --abort-on-oversize "$RSYSLOG_OUT_LOG" 1
tcpflood -Ttls -x "$fixtures/ca.pem" -Z "$fixtures/client-expired-cert.pem" -z "$fixtures/client-expired-key.pem" \
    -p "$TCPFLOOD_PORT2" -m1 -i1
wait_content 'expired' "$RSYSLOG_DYNNAME.warnings"
wait_file_lines --abort-on-oversize "$RSYSLOG_OUT_LOG" 2
shutdown_when_empty
wait_shutdown
seq_check
exit_test
