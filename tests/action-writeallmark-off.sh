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
# Oracle: the action with writeallmarkmessages="on" receives marks, while
# both "off" actions receive none. Action "skip" uses the simple submit path,
# action "skipnth" (execonlyeverynthtime) the complex one.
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
content_check "-- MARK --" "$RSYSLOG_OUT_LOG"
for f in "$RSYSLOG2_OUT_LOG" "$RSYSLOG_DYNNAME.nth.log"; do
	content_check "msgnum:" "$f" # the action did receive regular traffic
	if grep -q -- "-- MARK --" "$f"; then
		echo "FAIL: mark message written to $f although the action had traffic"
		grep -n -- "-- MARK --" "$f"
		error_exit 1
	fi
done
exit_test
