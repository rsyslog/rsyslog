#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A passive loopback endpoint keeps UDP open without negotiating a session.
# Wait for the explicit ten-second timeout. The extra time allows for
# scheduling and delivery of the diagnostic through the main queue.
. ${srcdir:=.}/diag.sh init
generate_conf
python3 - "$RSYSLOG_DYNNAME.port" <<'PY' &
import socket
import sys
import time
with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
    sock.bind(('127.0.0.1', 0))
    with open(sys.argv[1], 'w') as f:
        print(sock.getsockname()[1], file=f)
    time.sleep(35)
PY
peer=$!
trap 'kill "$peer" 2>/dev/null || true' EXIT
assign_file_content port "$RSYSLOG_DYNNAME.port"
add_conf '
module(load="../plugins/omdtls/.libs/omdtls")
local4.* action(type="omdtls" target="127.0.0.1" port="'$port'"
    queue.type="LinkedList" action.resumeRetryCount="0")
if $msg contains "omdtls: handshake" then
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
startup
injectmsg 0 1
TB_TEST_TIMEOUT=22 wait_content "omdtls: handshake.*timed out"
shutdown_when_empty
wait_shutdown
exit_test
