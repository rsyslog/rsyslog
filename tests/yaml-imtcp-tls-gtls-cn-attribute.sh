#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of imtcp-tls-gtls-cn-attribute.sh: the imtcp GnuTLS
# x509/name listener and its per-input StreamDriver.PrioritizeSAN setting are
# loaded from YAML. A CA-valid certificate whose only "CN=rsyslog-client" text
# sits inside an OU attribute must not be authorized; a certificate with the
# real CN=rsyslog-client must be. The oracle is exactly one accepted message
# (msgnum 1, from the real CN) per SAN priority mode after shutdown; the
# rejected attempt is sent with tcpflood --check-only, so no timing wait is
# involved beyond waiting for the one expected line.
. ${srcdir:=.}/diag.sh init
check_command_available openssl
require_plugin imtcp

CERTDIR="$RSYSLOG_DYNNAME.cn-attribute-certs"
mkdir -p "$CERTDIR"

make_cert() {
    local name="$1" subject="$2" serial="$3"
    openssl req -newkey rsa:2048 -nodes -keyout "$CERTDIR/$name.key" \
        -out "$CERTDIR/$name.csr" -subj "$subject" >/dev/null 2>&1 || error_exit 1
    openssl x509 -req -in "$CERTDIR/$name.csr" \
        -CA "$srcdir/tls-certs/ca.pem" -CAkey "$srcdir/tls-certs/ca-key.pem" \
        -set_serial "$serial" -days 1 -sha256 \
        -out "$CERTDIR/$name.pem" >/dev/null 2>&1 || error_exit 1
}
make_cert legit '/O=Tenant/CN=rsyslog-client' 2001
make_cert evil '/O=Tenant/OU=xCN=rsyslog-client' 2002

generate_conf
add_conf '
include(file="'${TESTCONF_NM}'.yaml")
'
add_yaml_conf 'global:'
add_yaml_conf "  defaultNetstreamDriverCAFile: \"${srcdir}/tls-certs/ca.pem\""
add_yaml_conf "  defaultNetstreamDriverCertFile: \"${srcdir}/tls-certs/cert.pem\""
add_yaml_conf "  defaultNetstreamDriverKeyFile: \"${srcdir}/tls-certs/key.pem\""
add_yaml_conf ''
add_yaml_conf 'modules:'
add_yaml_conf '  - load: "../plugins/imtcp/.libs/imtcp"'
add_yaml_conf '    StreamDriver.Name: "gtls"'
add_yaml_conf '    StreamDriver.Mode: "1"'
add_yaml_conf '    StreamDriver.AuthMode: "x509/name"'
add_yaml_conf '    PermittedPeer: ["rsyslog-client"]'
add_yaml_conf ''
add_yaml_conf 'templates:'
add_yaml_conf '  - name: msgOnly'
add_yaml_conf '    type: string'
add_yaml_conf '    string: "%msg%\n"'
add_yaml_conf ''
add_yaml_conf 'inputs:'
for priority in off on; do
    add_yaml_conf '  - type: imtcp'
    add_yaml_conf '    address: "127.0.0.1"'
    add_yaml_conf '    port: "0"'
    add_yaml_conf "    ruleset: \"$priority\""
    add_yaml_conf "    listenPortFileName: \"${RSYSLOG_DYNNAME}.$priority.tcpflood_port\""
    add_yaml_conf "    StreamDriver.PrioritizeSAN: \"$priority\""
done
add_yaml_conf ''
add_yaml_conf 'rulesets:'
for priority in off on; do
    add_yaml_conf "  - name: \"$priority\""
    add_yaml_conf '    actions:'
    add_yaml_conf '      - type: omfile'
    add_yaml_conf "        file: \"$RSYSLOG_OUT_LOG.$priority\""
    add_yaml_conf '        template: "msgOnly"'
done
startup

for priority in off on; do
    port=$(cat "$RSYSLOG_DYNNAME.$priority.tcpflood_port")
    tcpflood --check-only -p"$port" -m1 -i0 -Ttls \
        -x"$srcdir/tls-certs/ca.pem" \
        -Z"$CERTDIR/evil.pem" -z"$CERTDIR/evil.key"
    tcpflood -p"$port" -m1 -i1 -Ttls \
        -x"$srcdir/tls-certs/ca.pem" \
        -Z"$CERTDIR/legit.pem" -z"$CERTDIR/legit.key"
    wait_file_lines "$RSYSLOG_OUT_LOG.$priority" 1
done
shutdown_when_empty
wait_shutdown

for priority in off on; do
    out="$RSYSLOG_OUT_LOG.$priority"
    content_check 'msgnum:00000001' "$out"
    check_not_present 'msgnum:00000000' "$out"
    lines=$(wc -l < "$out")
    [ "$lines" -eq 1 ] || error_exit 1
done
exit_test
