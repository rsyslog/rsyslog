#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Exactly one decoder buffer followed by a sync flush must leave the
# stream ready for a final marker. The marker is sent only after the first 512
# messages were written, so that the receiver has already drained the full
# buffer and found no further input. Sent together, both parts could arrive in
# one read and miss that state.
# Oracle: the marker arrives and the count proves that both parts reached the
# receiver. With the old code the connection is closed after the first part.
. ${srcdir:=.}/diag.sh init
require_plugin imtcp
check_command_available python3

generate_conf
add_conf '
global(processInternalMessages="on")

module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp"
      port="0"
      listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port"
      compression.mode="stream:always"
      compression.driver="zlib")

template(name="rawline" type="string" string="%rawmsg%\n")

if $syslogtag contains "rsyslogd" then {
	action(type="omfile" file="'$RSYSLOG2_OUT_LOG'")
	stop
}

*.* action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="rawline")
'
startup
assign_tcpflood_port "$RSYSLOG_DYNNAME.tcpflood_port"

python3 - <<'PY' || error_exit 1
import os
import socket
import time
import zlib

port = int(os.environ["TCPFLOOD_PORT"])
outfile = os.environ["RSYSLOG_OUT_LOG"]
payload = (b"<13>" + b"m" * 123 + b"\n") * 512
compressor = zlib.compressobj()
with socket.create_connection(("127.0.0.1", port), timeout=10) as sock:
    sock.sendall(compressor.compress(payload) + compressor.flush(zlib.Z_SYNC_FLUSH))
    deadline = time.time() + 60
    while time.time() < deadline:
        if os.path.exists(outfile):
            with open(outfile, "rb") as out:
                if out.read().count(b"\n") >= 512:
                    break
        time.sleep(0.1)
    else:
        raise SystemExit("the first 512 messages did not arrive")
    sock.sendall(compressor.compress(b"<13>after-boundary\n") + compressor.flush())
PY
wait_content "after-boundary" "$RSYSLOG_OUT_LOG"
shutdown_when_empty
wait_shutdown
[ "$(wc -l < "$RSYSLOG_OUT_LOG")" -eq 513 ] || error_exit 1
exit_test
