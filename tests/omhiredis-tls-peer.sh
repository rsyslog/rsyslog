#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Both actions trust the same CA. The fixture has a name but no loopback
# IP identity. The explicit matching name ("named") must deliver a list entry,
# the numeric address alone ("numeric") must not, and the error must say how
# to fix it. With tls_verify_name="off",
# the numeric address must deliver ("unchecked") and a startup warning is
# logged, but a server certificate from a foreign CA is still refused
# ("foreignca"). rsyslogd messages are checked in a separate omfile.
# yaml-omhiredis-tls-peer.sh runs the same scenario with the actions
# configured in YAML (USE_YAML=yes).
. "${srcdir:=.}/diag.sh" init
require_plugin omhiredis ../contrib/omhiredis
start_redis
set_redis_tls_named
generate_conf
add_conf '
global(processInternalMessages="on")
:syslogtag, contains, "rsyslogd" action(type="omfile" file="'$RSYSLOG_DYNNAME'.internal.log")
'
if [ "${USE_YAML:-no}" = "yes" ]; then
	add_conf '
template(name="value" type="string" string="item")
include(file="'${TESTCONF_NM}'.yaml")
if $msg contains "msgnum:" then call to_redis
'
	add_yaml_conf 'modules:'
	add_yaml_conf '  - load: "../contrib/omhiredis/.libs/omhiredis"'
	add_yaml_conf ''
	add_yaml_conf 'rulesets:'
	add_yaml_conf '  - name: to_redis'
	add_yaml_conf '    actions:'
	for key in named numeric unchecked foreignca; do
		ca="$srcdir/tls-certs/ca.pem"
		add_yaml_conf '      - type: omhiredis'
		add_yaml_conf '        server: "127.0.0.1"'
		add_yaml_conf "        serverport: \"$REDIS_RANDOM_TLS_PORT\""
		add_yaml_conf '        use_tls: "on"'
		if [ "$key" = named ]; then
			add_yaml_conf '        sni: "testbench.rsyslog.com"'
		elif [ "$key" != numeric ]; then
			add_yaml_conf '        tls_verify_name: "off"'
		fi
		[ "$key" != foreignca ] || ca="$srcdir/testsuites/x.509/ca.pem"
		add_yaml_conf "        ca_cert_bundle: \"$ca\""
		add_yaml_conf "        client_cert: \"$srcdir/tls-certs/cert.pem\""
		add_yaml_conf "        client_key: \"$srcdir/tls-certs/key.pem\""
		add_yaml_conf "        key: \"$key\""
		add_yaml_conf '        mode: "queue"'
		add_yaml_conf '        template: "value"'
	done
else
add_conf '
module(load="../contrib/omhiredis/.libs/omhiredis")
template(name="value" type="string" string="item")
'
for key in named numeric unchecked foreignca; do
    peer=""
    ca="$srcdir/tls-certs/ca.pem"
    case "$key" in
        named) peer='sni="testbench.rsyslog.com"' ;;
        unchecked) peer='tls_verify_name="off"' ;;
        foreignca)
            peer='tls_verify_name="off"'
            ca="$srcdir/testsuites/x.509/ca.pem"
            ;;
    esac
    add_conf '
if $msg contains "msgnum:" then
    action(type="omhiredis" server="127.0.0.1" serverport="'$REDIS_RANDOM_TLS_PORT'"
           use_tls="on" '"$peer"'
           ca_cert_bundle="'$ca'"
           client_cert="'$srcdir/tls-certs/cert.pem'"
           client_key="'$srcdir/tls-certs/key.pem'"
           key="'$key'" mode="queue" template="value")
'
done
fi
startup
injectmsg 1 1
shutdown_when_empty
wait_shutdown
for key in named numeric unchecked foreignca; do
    redis_command "LLEN $key"
done > "$RSYSLOG_OUT_LOG"
stop_redis
cleanup_redis
printf '1\n0\n1\n0\n' | cmp - "$RSYSLOG_OUT_LOG" || error_exit 1
content_check 'Redis TLS handshake failed' "$RSYSLOG_DYNNAME.internal.log"
content_check 'certificate is not for "127.0.0.1", set sni' "$RSYSLOG_DYNNAME.internal.log"
content_check 'omhiredis: tls_verify_name="off"' "$RSYSLOG_DYNNAME.internal.log"
exit_test
