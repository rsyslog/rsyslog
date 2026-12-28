#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# part of the rsyslog project, released under ASL 2.0
# Checks action.writeallmarkmessages="off": a mark message is skipped by an
# action that took a regular message during the last half mark interval.
# immark emits a mark every 10 seconds; regular messages are injected every
# 200 ms for 16 seconds, so the first mark falls into busy traffic. The quiet
# period is 5 seconds. The action compares whole seconds, so a pause of more
# than 4 seconds between two regular messages is needed before a mark gets
# through. With a 4-second mark interval a pause of one second was enough,
# which a loaded host can produce.
# Action "skip" uses the simple submit path, action "skipnth"
# (execonlyeverynthtime="2") the complex one. All three actions see the same
# messages: the injected ones, the marks, and a few internal rsyslog messages
# at startup and shutdown.
# Oracle, checked after shutdown:
# - The output of "all" (writeallmarkmessages="on") holds the injected
#   messages 0..79 exactly once and in order, and a mark that has injected
#   messages before and after it. Without that the test would not show that
#   a mark arrived while the actions had traffic.
# - The output of "skip" is identical to the output of "all" with the mark
#   lines removed: every regular message is there and no mark.
# - The output of "skipnth" is identical to every second line of the output
#   of "all" with the mark lines removed. A mark that is not written but is
#   counted by execonlyeverynthtime would shift which regular messages the
#   action takes from there on, so this fails where a search for mark lines
#   alone would pass.
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=80
export IMDIAG_INJECTMSG_DELAY_MS=200
generate_conf
add_conf '
module(load="../plugins/immark/.libs/immark" interval="10")
template(name="outfmt" type="string" string="%msg%\n")
action(name="all" type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt"
       action.writeallmarkmessages="on")
action(name="skip" type="omfile" file="'$RSYSLOG2_OUT_LOG'" template="outfmt"
       action.writeallmarkmessages="off")
action(name="skipnth" type="omfile" file="'$RSYSLOG_DYNNAME'.nth.log" template="outfmt"
       action.writeallmarkmessages="off" action.execonlyeverynthtime="2")
'
startup
injectmsg
shutdown_when_empty
wait_shutdown

# $1 file with the expected content, $2 file to check, $3 what is checked
check_same_content() {
	if ! cmp -s "$1" "$2"; then
		echo "FAIL: $3"
		echo "expected (<) versus actual (>):"
		diff "$1" "$2"
		error_exit 1
	fi
}

content_check "-- MARK --" "$RSYSLOG_OUT_LOG"

# "all" must hold each injected message once and in order
for ((i = 0; i < NUMMESSAGES; ++i)); do
	printf ' msgnum:%08d:\n' "$i"
done > "$RSYSLOG_DYNNAME.msgnum.expected"
grep -F "msgnum:" "$RSYSLOG_OUT_LOG" > "$RSYSLOG_DYNNAME.msgnum.all"
check_same_content "$RSYSLOG_DYNNAME.msgnum.expected" "$RSYSLOG_DYNNAME.msgnum.all" \
	"injected messages in $RSYSLOG_OUT_LOG are not exactly 0..$((NUMMESSAGES - 1)) in order"

# a mark must have been emitted between two injected messages
if ! awk '
	/msgnum:/ { if (mark) between = 1; regular = 1; next }
	/-- MARK --/ { if (regular) mark = 1 }
	END { exit between ? 0 : 1 }' "$RSYSLOG_OUT_LOG"; then
	echo "FAIL: no mark message between injected messages in $RSYSLOG_OUT_LOG"
	grep -n -- "-- MARK --" "$RSYSLOG_OUT_LOG"
	error_exit 1
fi

for f in "$RSYSLOG2_OUT_LOG" "$RSYSLOG_DYNNAME.nth.log"; do
	content_check "msgnum:" "$f" # the action did receive regular traffic
	if grep -q -- "-- MARK --" "$f"; then
		echo "FAIL: mark message written to $f although the action had traffic"
		grep -n -- "-- MARK --" "$f"
		error_exit 1
	fi
done

# exact content of the two "off" outputs, derived from the "all" output
grep -v -F -- "-- MARK --" "$RSYSLOG_OUT_LOG" > "$RSYSLOG_DYNNAME.skip.expected"
check_same_content "$RSYSLOG_DYNNAME.skip.expected" "$RSYSLOG2_OUT_LOG" \
	"action skip did not write exactly the non-mark messages"
awk 'NR % 2 == 0' "$RSYSLOG_DYNNAME.skip.expected" > "$RSYSLOG_DYNNAME.nth.expected"
check_same_content "$RSYSLOG_DYNNAME.nth.expected" "$RSYSLOG_DYNNAME.nth.log" \
	"action skipnth did not write exactly every second non-mark message"
exit_test
