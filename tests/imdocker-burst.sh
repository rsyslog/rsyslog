#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check that every docker log frame becomes exactly one complete message, no
# matter how the frames are spread over the chunks that libcurl delivers.
# A loopback HTTP fixture supplies the Docker list/log endpoints; no Docker
# daemon is needed. It sends many frames in one chunk, frame headers cut at
# every position, a cut payload, a line longer than one 16KB frame, and a
# short frame without newline. The oracle is the exact output, in order.
# Waits bound real server readiness and record delivery, not elapsed startup.
. ${srcdir:=.}/diag.sh init
require_plugin imdocker ../contrib/imdocker
export NUMMESSAGES=642 # numbered messages sent by the fixture
server_pid=
cleanup_server() {
	if [ -n "$server_pid" ]; then
		kill "$server_pid" 2>/dev/null || true
		wait "$server_pid" 2>/dev/null || true
	fi
}
trap cleanup_server EXIT
"$PYTHON" "$srcdir/imdocker-burst-server.py" "$RSYSLOG_DYNNAME.http.port" >"$RSYSLOG_DYNNAME.http.log" 2>&1 &
server_pid=$!
wait_file_exists_for_process "$RSYSLOG_DYNNAME.http.port" "$server_pid" "$TB_TIMEOUT_STARTSTOP" "Docker API fixture" "$RSYSLOG_DYNNAME.http.log"
api_port=$(cat "$RSYSLOG_DYNNAME.http.port")

generate_conf
add_conf '
global(maxMessageSize="64k")
module(load="../contrib/imdocker/.libs/imdocker"
	DockerApiAddr="http://127.0.0.1:'$api_port'" ApiVersionStr="v1.27"
	PollingInterval="1" GetContainerLogOptions="timestamps=0&follow=0&stdout=1&stderr=0&tail=all")
template(name="outfmt" type="string" string="%msg%\n")
if $inputname == "imdocker" then action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
awk -v n="$NUMMESSAGES" 'BEGIN {
	for (i = 0; i < n; i++) printf "msgnum:%08d:\n", i
	for (i = 0; i < 16384; i++) printf "x"
	printf "long-end\nno-newline\nlast\n"
}' >"$RSYSLOG_DYNNAME.expected"

startup
wait_file_lines "$RSYSLOG_OUT_LOG" $((NUMMESSAGES + 3))
shutdown_when_empty
wait_shutdown
cmp "$RSYSLOG_DYNNAME.expected" "$RSYSLOG_OUT_LOG" || {
	echo "FAIL: output differs from the frames sent"
	diff "$RSYSLOG_DYNNAME.expected" "$RSYSLOG_OUT_LOG" | cut -c1-100 | head -20
	error_exit 1
}
cleanup_server
server_pid=
exit_test
