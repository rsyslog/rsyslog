#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Regression: a CA-valid certificate must not gain x509/name authorization from
# CN= text inside a non-CN subject attribute. The oracle is exactly one accepted
# message (the real permitted CN) for each SAN priority mode after shutdown.
. ${srcdir:=.}/diag.sh init
check_command_available openssl
require_plugin imtcp

CERTDIR="$RSYSLOG_DYNNAME.cn-attribute-certs"
mkdir -p "$CERTDIR"

make_cert() {
    local name="$1" subject="$2" serial="$3" extfile="${4:-}"
    openssl req -newkey rsa:2048 -nodes -keyout "$CERTDIR/$name.key" \
        -out "$CERTDIR/$name.csr" -subj "$subject" >/dev/null 2>&1 || error_exit 1
    local args=()
    if [ -n "$extfile" ]; then args=(-extfile "$extfile" -extensions client); fi
    openssl x509 -req -in "$CERTDIR/$name.csr" \
        -CA "$srcdir/tls-certs/ca.pem" -CAkey "$srcdir/tls-certs/ca-key.pem" \
        -set_serial "$serial" -days 1 -sha256 "${args[@]}" \
        -out "$CERTDIR/$name.pem" >/dev/null 2>&1 || error_exit 1
    openssl verify -CAfile "$srcdir/tls-certs/ca.pem" \
        "$CERTDIR/$name.pem" >/dev/null || error_exit 1
}

cat > "$CERTDIR/client.ext" <<'EOF'
[client]
subjectAltName=DNS:unpermitted.example
EOF
make_cert legit '/O=Tenant/CN=rsyslog-client' 1001
make_cert honest '/O=Tenant/CN=unpermitted.example' 1002
make_cert evil '/O=Tenant/OU=xCN=rsyslog-client' 1003
make_cert evil_san '/O=Tenant/OU=xCN=rsyslog-client' 1004 "$CERTDIR/client.ext"

# Sanity check the generated certificate used for the negative control.
openssl x509 -in "$CERTDIR/evil.pem" -noout -subject -nameopt RFC2253 \
    | grep -F 'OU=xCN=rsyslog-client' >/dev/null || error_exit 1

generate_conf
add_conf "$(cat <<CONF
global(defaultNetstreamDriverCAFile="$srcdir/tls-certs/ca.pem"
       defaultNetstreamDriverCertFile="$srcdir/tls-certs/cert.pem"
       defaultNetstreamDriverKeyFile="$srcdir/tls-certs/key.pem")
module(load="../plugins/imtcp/.libs/imtcp" StreamDriver.Name="gtls"
       StreamDriver.Mode="1" StreamDriver.AuthMode="x509/name"
       PermittedPeer=["rsyslog-client"])
input(type="imtcp" address="127.0.0.1" port="0" ruleset="off"
      listenPortFileName="$RSYSLOG_DYNNAME.off.tcpflood_port"
      StreamDriver.PrioritizeSAN="off")
input(type="imtcp" address="127.0.0.1" port="0" ruleset="on"
      listenPortFileName="$RSYSLOG_DYNNAME.on.tcpflood_port"
      StreamDriver.PrioritizeSAN="on")
template(name="msgOnly" type="string" string="%msg%\\n")
ruleset(name="off") { action(type="omfile" file="$RSYSLOG_OUT_LOG.off" template="msgOnly") }
ruleset(name="on") { action(type="omfile" file="$RSYSLOG_OUT_LOG.on" template="msgOnly") }
CONF
)"
startup

for priority in off on; do
    port=$(cat "$RSYSLOG_DYNNAME.$priority.tcpflood_port")
    for spec in 'evil:0' 'honest:1' 'evil_san:2' 'legit:3'; do
        name=${spec%%:*}
        num=${spec##*:}
        if [ "$name" = legit ]; then
            tcpflood -p"$port" -m1 -i"$num" -Ttls \
                -x"$srcdir/tls-certs/ca.pem" \
                -Z"$CERTDIR/$name.pem" -z"$CERTDIR/$name.key"
        else
            tcpflood --check-only -p"$port" -m1 -i"$num" -Ttls \
                -x"$srcdir/tls-certs/ca.pem" \
                -Z"$CERTDIR/$name.pem" -z"$CERTDIR/$name.key"
        fi
    done
    wait_file_lines "$RSYSLOG_OUT_LOG.$priority" 1
done
shutdown_when_empty
wait_shutdown

for priority in off on; do
    out="$RSYSLOG_OUT_LOG.$priority"
    content_check 'msgnum:00000003' "$out"
    check_not_present 'msgnum:00000000' "$out"
    check_not_present 'msgnum:00000001' "$out"
    check_not_present 'msgnum:00000002' "$out"
    lines=$(wc -l < "$out")
    [ "$lines" -eq 1 ] || error_exit 1
done
exit_test
