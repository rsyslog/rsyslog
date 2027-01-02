#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check that a periodic container list request that Docker never answers does
# not stop the log collection of the containers that are already followed.
# A loopback HTTP fixture accepts the second list request, does not answer it,
# and only then sends more log lines; no Docker daemon is needed. Without a
# time limit for that request, these lines never arrive. The oracle is the
# exact output plus the warning about the timeout. No fixed delay is used: the
# wait ends when the lines arrive.
. ${srcdir:=.}/diag.sh init
require_plugin imdocker ../contrib/imdocker
export NUMMESSAGES=10 # 5 lines before the stalled request, 5 after it
server_pid=
cleanup_server() {
	if [ -n "$server_pid" ]; then
		kill "$server_pid" 2>/dev/null || true
		wait "$server_pid" 2>/dev/null || true
	fi
}
trap cleanup_server EXIT
"$PYTHON" "$srcdir/imdocker-list-timeout-server.py" "$RSYSLOG_DYNNAME.http.port" >"$RSYSLOG_DYNNAME.http.log" 2>&1 &
server_pid=$!
wait_file_exists_for_process "$RSYSLOG_DYNNAME.http.port" "$server_pid" "$TB_TIMEOUT_STARTSTOP" "Docker API fixture" "$RSYSLOG_DYNNAME.http.log"
api_port=$(cat "$RSYSLOG_DYNNAME.http.port")

generate_conf
add_conf '
module(load="../contrib/imdocker/.libs/imdocker"
	DockerApiAddr="http://127.0.0.1:'$api_port'" ApiVersionStr="v1.27"
	PollingInterval="1" GetContainerLogOptions="timestamps=0&follow=1&stdout=1&stderr=0&tail=all")
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
if $inputname == "imdocker" then {
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
	stop
}
action(type="omfile" file="'$RSYSLOG_DYNNAME.internal.log'")
'
startup
wait_file_lines "$RSYSLOG_OUT_LOG" $NUMMESSAGES
shutdown_when_empty
wait_shutdown
seq_check
content_check "Docker did not return the container list within" "$RSYSLOG_DYNNAME.internal.log"
cleanup_server
server_pid=
exit_test
