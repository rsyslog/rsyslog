#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 by the rsyslog team
# This file is part of the rsyslog project, released under ASL 2.0
# A RELP session without syslog payloads still has open/close notifications.
# A transport connection without RELP open has neither. Assert the exact
# two internal log records after synchronized shutdown; the socket timeout
# bounds stalled loopback protocol I/O, not the event-delivery assertion.
. "${srcdir:=.}/diag.sh" init
check_command_available python3
if [ "${IMRELP_SESSION_TEST_YAML:-no}" = yes ]; then
    require_yaml_support
    generate_conf --yaml-only
    conf="${TESTCONF_NM}.yaml"
    # Add test options to the harness's existing global mapping.
    awk '{ print } /^global:$/ {
        print "  processInternalMessages: \"on\""
        print "  internalmsg.severity: \"info\""
    }' "$conf" > "$conf.tmp" && mv "$conf.tmp" "$conf" || error_exit 1
    sed "s|@OUTPUT@|$RSYSLOG_OUT_LOG|g" \
        "${srcdir}/testsuites/yaml-imrelp-session-notifications.yaml" >> "$conf" || error_exit 1
    # Internal messages use the default ruleset, not the input's ruleset.
    # YAML defines both test parameters; this include only selects the log sink.
    printf '%s\n' '$DefaultRuleset main' > "${RSYSLOG_DYNNAME}.defaults.conf" || error_exit 1
    add_yaml_conf "include:
  - file: \"$PWD/${RSYSLOG_DYNNAME}.defaults.conf\""
else
    generate_conf
    add_conf '
global(processInternalMessages="on" internalmsg.severity="info")
module(load="../plugins/imrelp/.libs/imrelp")
input(type="imrelp" address="127.0.0.1" port="0" name="relp-events"
      notifyOnConnectionOpen="on" notifyOnConnectionClose="on")
template(name="relp_event" type="string" string="%msg%\n")
if $msg contains "imrelp: RELP session " then
    action(type="omfile" file="'"$RSYSLOG_OUT_LOG"'" template="relp_event")
'
fi
startup
assign_single_tcp_listener_port TEST_RELP_PORT

PEER_PORT=$(python3 - "$TEST_RELP_PORT" <<'PYTHON'
import socket
import sys

target = ("127.0.0.1", int(sys.argv[1]))
with socket.create_connection(target, timeout=5) as session, session.makefile("rb") as response:
    # Keep both sockets live concurrently so their source ports differ.
    with socket.create_connection(target, timeout=5):
        pass
    offers = b"relp_version=0\ncommands=syslog\n"
    session.sendall(b"1 open " + str(len(offers)).encode() + b" " + offers + b"\n")
    header = response.readline()
    txnr, command, length, first_payload_line = header.split(b" ", 3)
    if (txnr, command) != (b"1", b"rsp") or first_payload_line != b"200 OK\n":
        raise RuntimeError(f"server did not accept the RELP open: {header!r}")
    remaining = int(length) + 1 - len(first_payload_line)
    if remaining < 0 or len(response.read(remaining)) != remaining:
        raise RuntimeError("truncated RELP open response")
    session.sendall(b"2 close 0\n")
    if response.readline() != b"2 rsp 0\n":
        raise RuntimeError("server did not acknowledge the RELP close")
    print(session.getsockname()[1])
PYTHON
) || error_exit 1

wait_file_lines "$RSYSLOG_OUT_LOG" 2
shutdown_when_empty
wait_shutdown
# Drop only the internal-message formatting and trailing rsyslog version tag.
sed -E 's/^ *//; s/ \[v[0-9][0-9A-Za-z.+~-]*\]$//' "$RSYSLOG_OUT_LOG" > "$RSYSLOG_DYNNAME.events"
EXPECTED="imrelp: RELP session opened peer=127.0.0.1 port=$PEER_PORT listener=relp-events
imrelp: RELP session closed peer=127.0.0.1 port=$PEER_PORT listener=relp-events"
cmp_exact "$RSYSLOG_DYNNAME.events"
exit_test
