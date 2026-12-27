#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
#
# reset $! replaces the tree, so it must drop the turbo snapshot as unset $!
# does. append_json() with a non-JSON input returns a NULL value, which
# leaves $! empty: the snapshot getter must not serve the old fields again.
# The rules do not begin with the space in front of "msgnum": the turbo parser of
# liblognorm 2.1.0 declines such a rule and the standard parser takes over, so
# the test would not reach the turbo code.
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
template(name="both" type="string" string="%$!num%|%$!%\n")

ruleset(name="normalize") {
	action(type="mmnormalize" turbo="on"
		rule="rule=:%-:char-to:g%gnum:%num:number%:")
	action(type="omfile" file="'$RSYSLOG_DYNNAME'.seq.log" template="num")
	reset $! = append_json("x", "y");
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="both")
}
'
startup
tcpflood -m"$NUMMESSAGES"
shutdown_when_empty
wait_shutdown

export SEQ_CHECK_FILE="$RSYSLOG_DYNNAME.seq.log"
seq_check 0 $((NUMMESSAGES - 1))
export SEQ_CHECK_FILE=""

lines=$(wc -l < "$RSYSLOG_OUT_LOG")
empty=$(grep -c -x '|' "$RSYSLOG_OUT_LOG")
if [ "$lines" -ne "$NUMMESSAGES" ] || [ "$empty" -ne "$NUMMESSAGES" ]; then
	printf '%s lines, %s fully empty, expected %s of each\n' \
		"$lines" "$empty" "$NUMMESSAGES"
	grep -v -x '|' "$RSYSLOG_OUT_LOG" | head -n 3
	error_exit 1
fi
exit_test
