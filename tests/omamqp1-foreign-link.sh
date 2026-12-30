#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# omamqp1 must end the connection if the peer starts a link of its own. The
# module never reads from such a link, so its messages would stay in memory.
# The peer is a small script, so no broker is needed. It writes the oracle:
# "closed" if omamqp1 leaves within ten seconds, "kept" if it stays connected.
# rsyslogd must also report the reason.
# A run that only checks the configuration connects as well. The peer ignores
# connections until the go file exists, which is after the start of the real
# rsyslogd. That one connects again after its reconnect delay (5 seconds).
. "${srcdir:=.}/diag.sh" init
require_plugin omamqp1 ../contrib/omamqp1
PORT_FILE="$RSYSLOG_DYNNAME.amqp.port"
RESULT_FILE="$RSYSLOG_DYNNAME.amqp.result"
GO_FILE="$RSYSLOG_DYNNAME.amqp.go"
test_error_exit_handler() {
	[ -n "$SERVER_PID" ] && kill "$SERVER_PID" 2>/dev/null
}
$PYTHON "$srcdir/amqp-hostile-peer.py" "$PORT_FILE" "$RESULT_FILE" "$GO_FILE" &
SERVER_PID=$!
assign_file_content PEER_PORT "$PORT_FILE"
generate_conf
add_conf '
global(processInternalMessages="on")
module(load="../contrib/omamqp1/.libs/omamqp1")
if $syslogtag contains "rsyslogd" then {
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
	stop
}
if $msg contains "never" then
	action(type="omamqp1" host="127.0.0.1:'$PEER_PORT'" target="testbench")
'
startup
touch "$GO_FILE"
wait_file_exists "$RESULT_FILE"
wait_content "unexpected session, link or delivery" "$RSYSLOG_OUT_LOG"
shutdown_immediate
wait_shutdown
wait "$SERVER_PID"
EXPECTED="closed" cmp_exact "$RESULT_FILE"
exit_test
