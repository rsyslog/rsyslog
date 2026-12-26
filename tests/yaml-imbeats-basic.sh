#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Verify YAML configuration accepts a basic imbeats event and preserves JSON
# fields, reserved metadata, and the cumulative ACK. A line feed between JSON
# tokens must be escaped in msg only. Under default best-effort
# startup, malformed peer arrays must not publish listener port files. A valid
# event/ACK plus synchronized shutdown makes absence a deterministic oracle.
. ${srcdir:=.}/diag.sh init
require_yaml_support

generate_conf --yaml-only
add_yaml_conf 'modules:'
add_yaml_conf '  - load: "../plugins/imbeats/.libs/imbeats"'
add_yaml_conf ''
add_yaml_conf 'templates:'
add_yaml_conf '  - name: outfmt'
add_yaml_conf '    type: string'
add_yaml_conf '    string: "%msg%|%$!message%|%$!metadata!imbeats!sequence%\n"'
add_yaml_conf ''
add_yaml_conf 'inputs:'
add_yaml_conf '  - type: imbeats'
add_yaml_conf '    port: "0"'
add_yaml_conf "    listenPortFileName: \"${RSYSLOG_DYNNAME}.invalid-first.port\""
add_yaml_conf '    PermittedPeer: ["bad*middle.invalid"]'
add_yaml_conf '  - type: imbeats'
add_yaml_conf '    port: "0"'
add_yaml_conf "    listenPortFileName: \"${RSYSLOG_DYNNAME}.invalid-tail.port\""
add_yaml_conf '    PermittedPeer: ["valid.example.com", "*.valid.bad*middle"]'
add_yaml_conf '  - type: imbeats'
add_yaml_conf '    port: "0"'
add_yaml_conf "    listenPortFileName: \"${RSYSLOG_DYNNAME}.imbeats.port\""
add_yaml_conf '    ruleset: main'
add_yaml_conf '    maxSessions: 1000'
add_yaml_conf '    workerThreads: 2'
add_yaml_conf '    starvationProtection.maxReads: 500'
add_yaml_conf ''
add_yaml_conf 'rulesets:'
add_yaml_conf '  - name: main'
add_yaml_conf '    script: |'
add_yaml_conf "      action(type=\"omfile\" file=\"${RSYSLOG_OUT_LOG}\" template=\"outfmt\")"

startup
assign_rs_port "$RSYSLOG_DYNNAME.imbeats.port"

python3 - "$RS_PORT" <<'PY'
import json
import socket
import struct
import sys

port = int(sys.argv[1])
payload = json.dumps({"message": "yaml"}, separators=(",", ":\n")).encode()
wire = b"2W" + struct.pack(">I", 1) + b"2J" + struct.pack(">I", 1) + struct.pack(">I", len(payload)) + payload

sock = socket.create_connection(("127.0.0.1", port))
sock.sendall(wire)
sock.recv(6)
sock.close()
PY

shutdown_when_empty
wait_shutdown

# shellcheck disable=SC2034
EXPECTED='{"message":#012"yaml"}|yaml|1'
cmp_exact

for port_file in "$RSYSLOG_DYNNAME.invalid-first.port" "$RSYSLOG_DYNNAME.invalid-tail.port"; do
    if [ -e "$port_file" ]; then
        echo "invalid imbeats permitted-peer input activated: $port_file"
        error_exit 1
    fi
done
exit_test
