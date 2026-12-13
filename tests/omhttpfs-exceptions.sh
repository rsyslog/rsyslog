#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Wait for the loopback server and one error per malformed CREATE reply.
# The action engine may retry suspended messages, so count APPEND only
# for the valid FileAlreadyExistsException control. It needs two POSTs
# (the initial APPEND and the retry) and must not emit a CREATE error.
. "${srcdir:=.}/diag.sh" init
require_plugin omhttpfs ../contrib/omhttpfs
cleanup_server() {
	kill "$server_pid" 2>/dev/null || true
	wait "$server_pid" 2>/dev/null || true
}
requests="$RSYSLOG_DYNNAME.requests"
"$PYTHON" "$srcdir/omhttpfs-server.py" "$RSYSLOG_DYNNAME.port" "$requests" >"$RSYSLOG_DYNNAME.server.log" 2>&1 &
server_pid=$!
trap cleanup_server EXIT
wait_file_exists_for_process "$RSYSLOG_DYNNAME.port" "$server_pid" "$TB_TIMEOUT_STARTSTOP" "HttpFS" "$RSYSLOG_DYNNAME.server.log"
port=$(cat "$RSYSLOG_DYNNAME.port")
generate_conf
add_conf '
module(load="../contrib/omhttpfs/.libs/omhttpfs")
if $msg contains "msgnum:" then {
'
for name in empty missing wrong exists; do
	add_conf 'action(type="omhttpfs" host="127.0.0.1" port="'"$port"'" file="/'"$name"'" action.resumeRetryCount="0")'
done
add_conf '}
if $msg contains "omhttpfs: Create failed" then action(type="omfile" file="'"$RSYSLOG_OUT_LOG"'")
'
startup
injectmsg 0 1
for name in empty missing wrong; do
	wait_content "Create failed HTTP 500: /$name"
done
wait_content "PUT exists" "$requests"
shutdown_when_empty
wait_shutdown
check_not_present "Create failed HTTP 500: /exists"
[ "$(grep -c '^POST exists$' "$requests")" -eq 2 ] || { cat "$requests"; error_exit 1; }
exit_test
