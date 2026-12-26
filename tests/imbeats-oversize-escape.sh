#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# Verify that imbeats escapes control characters without hiding an oversize
# event from the global oversize handling. The input has no size settings of
# its own, so the core must handle the event: here, it writes it to the error
# file and keeps the complete text (mode "accept").
#
# Stimulus: one JSON event of 214 bytes with a line feed between two tokens and
# a global maxMessageSize of 128. Escaping turns the line feed into 4 bytes, so
# the text has 217 bytes. A second event of 315 bytes has 300 line feeds, which
# would make it 1215 bytes.
#
# Oracle: the complete escaped text of 217 bytes with the decoded field, and a
# record in the oversize error file. If escaping cut the text to the limit, the
# text would be shorter and there would be no error file. The second event may
# grow by maxMessageSize only: 315 + 128 = 443 bytes, that is 108 escaped line
# feeds after the first 11 bytes. More would mean that escaping can multiply
# the memory needed for a very large record.
. ${srcdir:=.}/diag.sh init

if [ "${USE_YAML:-no}" = "yes" ]; then
	require_yaml_support
	generate_conf --yaml-only
	add_yaml_conf 'global:'
	add_yaml_conf '  maxMessageSize: "128"'
	add_yaml_conf '  oversizemsg.input.mode: "accept"'
	add_yaml_conf "  oversizemsg.errorfile: \"${RSYSLOG_DYNNAME}.oversize.log\""
	add_yaml_conf ''
	add_yaml_conf 'modules:'
	add_yaml_conf '  - load: "../plugins/imbeats/.libs/imbeats"'
	add_yaml_conf ''
	add_yaml_conf 'templates:'
	add_yaml_conf '  - name: outfmt'
	add_yaml_conf '    type: string'
	add_yaml_conf '    string: "%rawmsg%|%$!message%\n"'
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
else
	generate_conf
	add_conf '
global(maxMessageSize="128" oversizemsg.input.mode="accept"
       oversizemsg.errorfile="'$RSYSLOG_DYNNAME'.oversize.log")
module(load="../plugins/imbeats/.libs/imbeats")
template(name="outfmt" type="string" string="%rawmsg%|%$!message%\n")
input(type="imbeats" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.imbeats.port"
      ruleset="main")
ruleset(name="main") {
  action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
fi

startup
assign_rs_port "$RSYSLOG_DYNNAME.imbeats.port"

if ! $PYTHON - "$RS_PORT" <<'PY'
import socket
import struct
import sys

first = ('{"message":\n"%s"}' % ("x" * 199)).encode()
assert len(first) == 214
second = ('{"message":%s"y"}' % ("\n" * 300)).encode()
assert len(second) == 315
with socket.create_connection(("127.0.0.1", int(sys.argv[1])), timeout=15) as sock:
    sock.settimeout(15)
    for payload in (first, second):
        sock.sendall(b"2W" + struct.pack(">I", 1) + b"2J" + struct.pack(">II", 1, len(payload)) + payload)
        got = b""
        while len(got) < 6:
            chunk = sock.recv(6 - len(got))
            if not chunk:
                raise SystemExit("no ACK received")
            got += chunk
PY
then
	error_exit 1
fi

shutdown_when_empty
wait_shutdown

value=$(printf 'x%.0s' $(seq 199))
escaped=$(printf '#012%.0s' $(seq 108))
EXPECTED="{\"message\":#012\"$value\"}|$value
{\"message\":$escaped|y"
export EXPECTED
cmp_exact
content_check '#012' "$RSYSLOG_DYNNAME.oversize.log"
exit_test
