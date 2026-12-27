#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
#
# Copyright 2026 Jérémie Jourdin.
#
# RainerScript exists() on a field that only lives in the turbo snapshot.
# Nothing touches $! before the test, so the message is still turbo-only when
# exists() runs. Every record must take the "exists" branch; the "missing"
# branch output must stay empty.
# The rules do not begin with the space in front of "msgnum": the turbo parser of
# liblognorm 2.1.0 declines such a rule and the standard parser takes over, so
# the test would not reach the turbo code.
# This test also guards the other turbo tests, which use the same kind of rule:
# it runs with debug output going to a file, and fails if mmnormalize does not
# report a ready turbo context or reports that it fell back to the standard
# parser. Without this check, the tests pass even if turbo is never used.
. ${srcdir:=.}/diag.sh init
require_plugin imtcp
require_plugin mmnormalize

export NUMMESSAGES="${NUMMESSAGES:-1000}"

generate_conf
add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
module(load="../plugins/mmnormalize/.libs/mmnormalize")

input(type="imtcp" port="0"
	listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port"
	ruleset="normalize")

template(name="num" type="string" string="%$!num%\n")

ruleset(name="normalize") {
	action(type="mmnormalize" turbo="on"
		rule="rule=:%-:char-to:g%gnum:%num:number%:")
	if exists($!num) then {
		action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="num")
	} else {
		action(type="omfile" file="'$RSYSLOG2_OUT_LOG'" template="num")
	}
}
'
export RSYSLOG_DEBUG="debug nostdout"
export RSYSLOG_DEBUGLOG="$RSYSLOG_DYNNAME.debuglog"
startup
unset RSYSLOG_DEBUG RSYSLOG_DEBUGLOG
tcpflood -m"$NUMMESSAGES"
shutdown_when_empty
wait_shutdown
if [ -s "$RSYSLOG2_OUT_LOG" ]; then
	printf 'exists($!num) was false for %s turbo-only records\n' \
		"$(wc -l < "$RSYSLOG2_OUT_LOG")"
	error_exit 1
fi
content_check "mmnormalize: turbo worker context ready" "$RSYSLOG_DYNNAME.debuglog"
check_not_present "falling back to standard" "$RSYSLOG_DYNNAME.debuglog"
seq_check 0 $((NUMMESSAGES - 1))
exit_test
