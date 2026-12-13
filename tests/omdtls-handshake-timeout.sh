#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# omdtls must give up a DTLS handshake with a peer that never answers.
# A passive loopback endpoint keeps the UDP port open without negotiating a
# session, so without a handshake limit the action would wait forever.
# Oracle: the "omdtls: handshake ... timed out after <n> ms" error appears,
# naming the default 10000 ms (or 2000 ms when OMDTLS_HS_TIMEOUT_YAML=1 sets
# handshakeTimeout as a native YAML action parameter; see
# yaml-omdtls-handshake-timeout.sh). The wait allows the timeout plus time for
# scheduling and delivering the diagnostic through the main queue.
. ${srcdir:=.}/diag.sh init
generate_conf
python3 - "$RSYSLOG_DYNNAME.port" <<'PY' &
import os
import socket
import sys
import time
with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
    sock.bind(('127.0.0.1', 0))
    # publish the port file atomically: write and close a temp file, then rename
    with open(sys.argv[1] + '.tmp', 'w') as f:
        print(sock.getsockname()[1], file=f)
    os.rename(sys.argv[1] + '.tmp', sys.argv[1])
    time.sleep(35)
PY
peer=$!
trap 'kill "$peer" 2>/dev/null || true' EXIT
assign_file_content port "$RSYSLOG_DYNNAME.port"
if [ "${OMDTLS_HS_TIMEOUT_YAML:-0}" = "1" ]; then
	expected_ms=2000
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
modules:
  - load: "../plugins/omdtls/.libs/omdtls"
rulesets:
  - name: dtlsout
    filter: "local4.*"
    actions:
      - type: omdtls
        target: "127.0.0.1"
        port: "$port"
        handshakeTimeout: "2000"
        queue.type: LinkedList
        action.resumeRetryCount: "0"
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
call dtlsout
'
else
	expected_ms=10000
	add_conf '
module(load="../plugins/omdtls/.libs/omdtls")
local4.* action(type="omdtls" target="127.0.0.1" port="'$port'"
    queue.type="LinkedList" action.resumeRetryCount="0")
'
fi
add_conf '
if $msg contains "omdtls: handshake" then
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
startup
injectmsg 0 1
TB_TEST_TIMEOUT=22 wait_content "omdtls: handshake.*timed out after $expected_ms ms"
shutdown_when_empty
wait_shutdown
exit_test
