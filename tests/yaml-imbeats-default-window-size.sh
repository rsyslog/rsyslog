#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# YAML companion of imbeats-default-window-size.sh. Verify through a YAML
# configuration that the default maxWindowSize of imbeats (no maxWindowSize
# set) accepts a window of 8192 events (well above the Beats Logstash output
# default bulk_max_size of 2048; senders have been seen announcing 2560) and rejects a window announcing 8193 events.
#
# Oracle: (1) the 8192-event window is ACKed with sequence number 8192 and the
# output file holds exactly 8192 events; (2) a connection announcing a window
# of 8193 events is closed by the server without any ACK (peer sees EOF or a
# reset, never data) and delivers no event. The server-side rejection is
# immediate, so the 15 s read timeout only bounds a hang.
. ${srcdir:=.}/diag.sh init
require_yaml_support

generate_conf --yaml-only
add_yaml_conf 'modules:'
add_yaml_conf '  - load: "../plugins/imbeats/.libs/imbeats"'
add_yaml_conf ''
add_yaml_conf 'templates:'
add_yaml_conf '  - name: outfmt'
add_yaml_conf '    type: string'
add_yaml_conf '    string: "%msg%\n"'
add_yaml_conf ''
add_yaml_conf 'inputs:'
add_yaml_conf '  - type: imbeats'
add_yaml_conf '    port: "0"'
add_yaml_conf "    listenPortFileName: \"${RSYSLOG_DYNNAME}.imbeats.port\""
add_yaml_conf '    ruleset: main'
add_yaml_conf ''
add_yaml_conf 'rulesets:'
add_yaml_conf '  - name: main'
add_yaml_conf '    script: |'
add_yaml_conf "      action(type=\"omfile\" file=\"${RSYSLOG_OUT_LOG}\" template=\"outfmt\")"

startup
assign_rs_port "$RSYSLOG_DYNNAME.imbeats.port"

if ! $PYTHON - "$RS_PORT" > "$RSYSLOG_DYNNAME.imbeats.ack" <<'PY'
import socket
import struct
import sys

port = int(sys.argv[1])
payload = b'{"message":"x"}'

# 8192 events in one window: must be ACKed
wire = b"2W" + struct.pack(">I", 8192)
for seq in range(1, 8193):
    wire += b"2J" + struct.pack(">II", seq, len(payload)) + payload
with socket.create_connection(("127.0.0.1", port), timeout=15) as sock:
    sock.settimeout(15)
    sock.sendall(wire)
    got = b""
    while len(got) < 6:
        chunk = sock.recv(6 - len(got))
        if not chunk:
            break
        got += chunk
print(got.hex())

# a window announcing 8193 events: must be closed without ACK
with socket.create_connection(("127.0.0.1", port), timeout=15) as sock:
    sock.settimeout(15)
    try:
        sock.sendall(b"2W" + struct.pack(">I", 8193))
        data = sock.recv(6)
    except (ConnectionResetError, BrokenPipeError):
        data = b""
    except (TimeoutError, socket.timeout):
        raise SystemExit("server did not close the connection for a 8193-event window")
    if data:
        raise SystemExit(f"unexpected data for rejected window: {data.hex()}")
PY
then
	error_exit 1
fi

shutdown_when_empty
wait_shutdown

test "$(cat "$RSYSLOG_DYNNAME.imbeats.ack")" = "324100002000" || { echo "FAIL: unexpected ACK: $(cat "$RSYSLOG_DYNNAME.imbeats.ack")"; error_exit 1; }
n=$(wc -l < "$RSYSLOG_OUT_LOG")
test "$n" -eq 8192 || { echo "FAIL: expected 8192 events, got $n"; error_exit 1; }

exit_test
