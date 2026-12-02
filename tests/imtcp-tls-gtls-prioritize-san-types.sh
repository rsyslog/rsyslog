#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
# With StreamDriver.PrioritizeSAN="on" the gtls driver must not authorize a
# peer by its CN when the certificate carries subject alternative names of
# any type, and an over-long SAN entry must not hide the entries after it.
# This matches the ossl driver.
#
# Setup: certificates from the testbench CA, PermittedPeer "rsyslog-client":
#   0 uri_only:  CN=rsyslog-client, SAN URI only                -> rejected
#   1 long_first: CN=rsyslog-client, SAN long URI, DNS other     -> rejected
#   2 long_dns:  CN=other, SAN long URI, DNS rsyslog-client      -> accepted
#   3 plain:     CN=rsyslog-client, no SAN                       -> accepted
# Oracle: after shutdown the output holds exactly messages 2 and 3.
. ${srcdir:=.}/diag.sh init
check_command_available openssl
require_plugin imtcp

CERTDIR="$RSYSLOG_DYNNAME.san-type-certs"
mkdir -p "$CERTDIR"
LONGURI="https://example.net/$(printf 'a%.0s' $(seq 1 1100))"

make_cert() {
    local name="$1" subject="$2" serial="$3" san="${4:-}"
    local args=()
    openssl req -newkey rsa:2048 -nodes -keyout "$CERTDIR/$name.key" \
        -out "$CERTDIR/$name.csr" -subj "$subject" >/dev/null 2>&1 || error_exit 1
    if [ -n "$san" ]; then
        printf '[client]\nsubjectAltName=%s\n' "$san" > "$CERTDIR/$name.ext"
        args=(-extfile "$CERTDIR/$name.ext" -extensions client)
    fi
    openssl x509 -req -in "$CERTDIR/$name.csr" \
        -CA "$srcdir/tls-certs/ca.pem" -CAkey "$srcdir/tls-certs/ca-key.pem" \
        -set_serial "$serial" -days 1 -sha256 "${args[@]}" \
        -out "$CERTDIR/$name.pem" >/dev/null 2>&1 || error_exit 1
    openssl verify -CAfile "$srcdir/tls-certs/ca.pem" \
        "$CERTDIR/$name.pem" >/dev/null || error_exit 1
}

make_cert uri_only '/O=Tenant/CN=rsyslog-client' 2001 'URI:https://example.net/client'
make_cert long_first '/O=Tenant/CN=rsyslog-client' 2002 "URI:$LONGURI,DNS:other.example"
make_cert long_dns '/O=Tenant/CN=other.example' 2003 "URI:$LONGURI,DNS:rsyslog-client"
make_cert plain '/O=Tenant/CN=rsyslog-client' 2004

generate_conf
add_conf "$(cat <<CONF
global(defaultNetstreamDriverCAFile="$srcdir/tls-certs/ca.pem"
       defaultNetstreamDriverCertFile="$srcdir/tls-certs/cert.pem"
       defaultNetstreamDriverKeyFile="$srcdir/tls-certs/key.pem")
module(load="../plugins/imtcp/.libs/imtcp" StreamDriver.Name="gtls"
       StreamDriver.Mode="1" StreamDriver.AuthMode="x509/name"
       StreamDriver.PrioritizeSAN="on" PermittedPeer=["rsyslog-client"])
input(type="imtcp" address="127.0.0.1" port="0"
      listenPortFileName="$RSYSLOG_DYNNAME.tcpflood_port")
template(name="msgOnly" type="string" string="%msg%\\n")
action(type="omfile" file="$RSYSLOG_OUT_LOG" template="msgOnly")
CONF
)"
startup
assign_tcpflood_port "$RSYSLOG_DYNNAME.tcpflood_port"

for spec in 'uri_only:0' 'long_first:1' 'long_dns:2' 'plain:3'; do
    name=${spec%%:*}
    num=${spec##*:}
    case "$name" in
    long_dns|plain) check="" ;;
    *) check="--check-only" ;;
    esac
    tcpflood $check -m1 -i"$num" -Ttls -x"$srcdir/tls-certs/ca.pem" \
        -Z"$CERTDIR/$name.pem" -z"$CERTDIR/$name.key"
done
wait_file_lines "$RSYSLOG_OUT_LOG" 2
shutdown_when_empty
wait_shutdown

content_check 'msgnum:00000002'
content_check 'msgnum:00000003'
check_not_present 'msgnum:00000000'
check_not_present 'msgnum:00000001'
exit_test
