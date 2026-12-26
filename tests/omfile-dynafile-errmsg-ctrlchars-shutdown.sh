#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
#
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
#
# Error messages emitted while rsyslogd shuts down must not carry control
# characters to stderr.
#
# Once input termination has started, rsyslogd (in foreground mode) no longer
# routes error messages through logmsgInternal(), which flattens control
# characters, but prints them via dfltErrLogger() directly to stderr. A
# dynafile name built from a message property can contain a newline; omfile
# quotes that name in its "path traversal blocked" error. Without filtering,
# the text after the newline appears as a separate stderr line (and thus as
# a separate journal entry under systemd).
#
# Setup: the dynafile property contains "../" (so omfile rejects the path)
# and a newline followed by "FORGED". The action queue processes one message
# per dequeue with a 1 s slowdown and has a long shutdown timeout, so most of
# the messages are still queued when shutdown starts and are processed on
# the shutdown path.
#
# Oracle: rsyslogd stderr (the behavior under test is process-level stderr
# emission, so the normal omfile output cannot be used). It must contain at
# least one "rsyslog internal message" line for the blocked path, which
# proves the shutdown path was taken, and no line may start with "FORGED".
. ${srcdir:=.}/diag.sh init
require_plugin imtcp
export NUMMESSAGES=5
export JAIL="${RSYSLOG_DYNNAME}.jail"
export STDERR_LOG="${RSYSLOG_DYNNAME}.rsyslogd-stderr.log"
rm -rf "$JAIL"
mkdir -p "${JAIL}/base"

generate_conf
add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")
template(name="dynfile" type="string" string="'$JAIL'/base/%$!h%.log")

if $msg contains "msgnum:" then {
	set $!h = "../escape\nFORGED: injected line";
	action(type="omfile" dynafile="dynfile"
	       queue.type="LinkedList" queue.dequeueBatchSize="1"
	       queue.dequeueSlowdown="1000000" queue.timeoutShutdown="60000")
}
'

export RS_REDIR=">\"$STDERR_LOG\" 2>&1"
startup
unset RS_REDIR
tcpflood -m $NUMMESSAGES
shutdown_immediate
wait_shutdown

content_check "rsyslog internal message" "$STDERR_LOG"
content_check "dynafile path traversal blocked" "$STDERR_LOG"
check_not_present "^FORGED" "$STDERR_LOG"

rm -rf "$JAIL"
exit_test
