#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Match the fixture certificate by its name over loopback. Three list
# entries in reverse order confirm an authenticated Redis connection.
# yaml-imhiredis-tls-use-cert.sh runs the same scenario with the input
# configured in YAML (USE_YAML=yes).
# With REDIS_TLS_VERIFY_NAME=off (imhiredis-tls-verify-name-off.sh), sni is
# left out and tls_verify_name="off" is set: the same records must arrive
# although the certificate does not contain the address, and a startup
# warning is logged (rsyslogd messages go to a separate omfile).
# added 2025-11-03 by Théo Bertin, released under ASL 2.0
## Uncomment for debugging
#export RS_REDIR=-d

. "${srcdir:=.}/diag.sh" init

start_redis
set_redis_tls_named

redis_command "RPUSH mykey message1"
redis_command "RPUSH mykey message2"
redis_command "RPUSH mykey message3"

if [ "${REDIS_TLS_VERIFY_NAME:-on}" = "off" ]; then
	peer='tls_verify_name="off"'
	yaml_peer='tls_verify_name: "off"'
else
	peer='sni="testbench.rsyslog.com"'
	yaml_peer='sni: "testbench.rsyslog.com"'
fi
generate_conf
if [ "${USE_YAML:-no}" = "yes" ]; then
	add_conf 'include(file="'${TESTCONF_NM}'.yaml")'
	add_yaml_conf 'modules:'
	add_yaml_conf '  - load: "../contrib/imhiredis/.libs/imhiredis"'
	add_yaml_conf ''
	add_yaml_conf 'inputs:'
	add_yaml_conf '  - type: imhiredis'
	add_yaml_conf '    server: "127.0.0.1"'
	add_yaml_conf "    port: \"$REDIS_RANDOM_TLS_PORT\""
	add_yaml_conf '    use_tls: "on"'
	add_yaml_conf "    $yaml_peer"
	add_yaml_conf "    ca_cert_bundle: \"$srcdir/tls-certs/ca.pem\""
	add_yaml_conf "    client_cert: \"$srcdir/tls-certs/cert.pem\""
	add_yaml_conf "    client_key: \"$srcdir/tls-certs/key.pem\""
	add_yaml_conf '    key: "mykey"'
	add_yaml_conf '    mode: "queue"'
	add_yaml_conf '    ruleset: "redis"'
else
	add_conf '
module(load="../contrib/imhiredis/.libs/imhiredis")
input(type="imhiredis"
        server="127.0.0.1"
        port="'$REDIS_RANDOM_TLS_PORT'"
        use_tls="on"
        '"$peer"'
        ca_cert_bundle="'$srcdir/tls-certs/ca.pem'"
        client_cert="'$srcdir/tls-certs/cert.pem'"
        client_key="'$srcdir/tls-certs/key.pem'"
        key="mykey"
        mode="queue"
        ruleset="redis")
'
fi
add_conf '
global(localhostname="server" processInternalMessages="on")
:syslogtag, contains, "rsyslogd" action(type="omfile" file="'$RSYSLOG_DYNNAME'.internal.log")
& stop
template(name="outfmt" type="string" string="%$/num% %msg%\n")

ruleset(name="redis") {
  set $/num = cnum($/num + 1);
  action(type="omfile"
            file="'$RSYSLOG_OUT_LOG'"
            template="outfmt")
}

action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
startup
wait_file_lines "$RSYSLOG_OUT_LOG" 3
shutdown_when_empty
wait_shutdown

stop_redis

# Opposite order
content_check '1 message3'
content_check '2 message2'
content_check '3 message1'
if [ "${REDIS_TLS_VERIFY_NAME:-on}" = "off" ]; then
	content_check 'imhiredis: tls_verify_name="off"' "$RSYSLOG_DYNNAME.internal.log"
fi

# Removes generated configuration file, log and pid files
cleanup_redis

exit_test
