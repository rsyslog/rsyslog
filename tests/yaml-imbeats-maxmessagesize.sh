#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# YAML companion of imbeats-maxmessagesize.sh. Verify the per-input maxMessageSize of imbeats: it may only LOWER the global
# maxMessageSize for one input. Two inputs share a global limit of 600 bytes;
# "capped" limits the stored raw message to 60 bytes, "uncapped" has no own limit.
#
# Oracle: both inputs receive the same 195-byte JSON event, which starts with
# "{" and a line feed. Escaping turns the line feed into "#012" and must not
# push the text over the limit of the input: the raw message of the capped
# input must be exactly 60 bytes long, the one of the uncapped input the full
# 198 bytes, and the parsed field $!message must carry the complete
# value in both cases (only the raw text is cut, not the parsed event).
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
include(file="'${RSYSLOG_DYNNAME}'.yaml")
'

cat > "${RSYSLOG_DYNNAME}.yaml" <<YAMLEOF
global:
  maxMessageSize: "600"

modules:
  - load: "../plugins/imbeats/.libs/imbeats"

inputs:
  - type: imbeats
    name: capped
    port: "0"
    listenPortFileName: "${RSYSLOG_DYNNAME}.port1"
    maxMessageSize: "60"
    oversizemsg.errorfile: "${RSYSLOG_DYNNAME}.oversize.log"
    oversizemsg.report: "off"
    oversizemsg.input.mode: "truncate"
    ruleset: main
  - type: imbeats
    name: uncapped
    port: "0"
    listenPortFileName: "${RSYSLOG_DYNNAME}.port2"
    ruleset: main

templates:
  - name: outfmt
    type: string
    string: "%inputname%|%rawmsg%|%\$!message%\\n"

rulesets:
  - name: main
    script: |
      action(type="omfile" file="${RSYSLOG_OUT_LOG}" template="outfmt")
YAMLEOF

startup
assign_tcpflood_port "$RSYSLOG_DYNNAME.port1"
assign_tcpflood_port2 "$RSYSLOG_DYNNAME.port2"

if ! $PYTHON - "$TCPFLOOD_PORT" "$TCPFLOOD_PORT2" <<'PY'
import socket
import struct
import sys

# 195-byte JSON event with a 180-byte message value
value = "x" * 180
payload = ('{\n"message":"%s"}' % value).encode()
assert len(payload) == 195
for port in (int(sys.argv[1]), int(sys.argv[2])):
    wire = b"2W" + struct.pack(">I", 1) + b"2J" + struct.pack(">II", 1, len(payload)) + payload
    with socket.create_connection(("127.0.0.1", port), timeout=15) as sock:
        sock.settimeout(15)
        sock.sendall(wire)
        got = b""
        while len(got) < 6:
            chunk = sock.recv(6 - len(got))
            if not chunk:
                break
            got += chunk
        if len(got) != 6:
            raise SystemExit("no ACK received")
PY
then
	error_exit 1
fi

shutdown_when_empty
wait_shutdown

check_len() { # input field expected
	local got
	got=$(grep "^$1|" $RSYSLOG_OUT_LOG | head -n1 | cut -d'|' -f$2 | tr -d "\n" | awk '{print length($0)}')
	if [ "$got" != "$3" ]; then
		echo "FAIL: input $1 field $2 length $got, expected $3"
		cat $RSYSLOG_OUT_LOG
		error_exit 1
	fi
}
check_len capped 2 60
check_len capped 3 180
check_len uncapped 2 198
check_len uncapped 3 180

# per-input oversizemsg.errorfile: the oversize message of the capped input (and only that
# input) is written to its own error file; oversizemsg.input.mode="truncate" must not split
test -s $RSYSLOG_DYNNAME.oversize.log || { echo "FAIL: per-input oversize errorfile is empty"; error_exit 1; }
content_check '"inputname": "capped"' $RSYSLOG_DYNNAME.oversize.log
check_not_present 'uncapped' $RSYSLOG_DYNNAME.oversize.log

exit_test
