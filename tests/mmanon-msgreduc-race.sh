#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Regression test for a use-after-free race in "last message repeated n
# times" processing ($RepeatedMsgReduction on).
#
# The ratelimiter used to retain a reference to the very message object it
# passed on for regular processing. When the next message arrived, the
# input thread compared it against that retained object (MSG, HOSTNAME,
# PROCID, APPNAME) while a queue worker might be running the ruleset on the
# same object. mmanon in ipv4.mode="random" rewrites MSG via
# MsgReplaceMSG(), which reallocates the raw message buffer when the text
# grows, so the input thread could read freed memory. The ratelimiter now
# keeps a private duplicate instead.
#
# Stimulus: distinct consecutive messages (different msgnum) over a single
# imtcp session. Each carries a > 100 byte payload (heap allocated raw
# message) with short IPv4 addresses such as 1.1.1.1 that grow when mmanon
# randomizes them, forcing a realloc on the worker thread.
# Pacing: tcpflood sends one message per batch (-b1) and sleeps $PACE_US
# microseconds between messages, so each message tends to arrive in its
# own TCP read and is submitted on its own. The worker then processes
# message n while the input thread compares message n+1 against it, which
# is the racy window. With a few hundred microseconds of pause the worker
# usually finishes before the next message arrives and the race is rarely
# hit; with 10us the unfixed code failed in 20 of 20 local ASan runs.
#
# Functional oracle: every message arrives exactly once (each one is
# distinct, so none may be reduced), mmanon did rewrite the addresses, and
# rsyslogd shuts down cleanly.
# Memory-safety oracle: in a normal build this test cannot detect the race.
# It is caught by the ASan lane (heap-use-after-free in
# doLastMessageRepeatedNTimes() aborts rsyslogd, so shutdown and count
# checks fail) and should be caught by the TSan lane (data race report with
# halt_on_error). There is intentionally no -vg variant: valgrind
# serializes threads and did not detect the bug on unfixed code.
# The race is timing dependent; detection is likely, not guaranteed.
# added 2026-11-15, released under ASL 2.0
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=${NUMMESSAGES:-3000}
export PACE_US=${PACE_US:-10}
generate_conf
add_conf '
$RepeatedMsgReduction on
module(load="../plugins/mmanon/.libs/mmanon")
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port" ruleset="rs")

template(name="outfmt" type="string" string="%msg%\n")
ruleset(name="rs") {
	action(type="mmanon" ipv4.mode="random" ipv4.bits="32")
	action(type="omfile" template="outfmt" file="'$RSYSLOG_OUT_LOG'")
}
'
startup
PAD=$(printf 'A%.0s' $(seq 1 150))
tcpflood -m "$NUMMESSAGES" -b1 -W "$PACE_US" -j "$PAD 1.1.1.1 2.2.2.2 3.3.3.3 4.4.4.4 tail "
shutdown_when_empty
wait_shutdown
content_count_check '{"msgnum":' "$NUMMESSAGES"
content_count_check --regex ' 1\.1\.1\.1 ' 0
exit_test
