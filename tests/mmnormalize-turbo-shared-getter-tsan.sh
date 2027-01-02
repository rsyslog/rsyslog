#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
#
# Copyright 2026 Jérémie Jourdin.
#
# A turbo-normalized message is shared by reference with an asynchronous
# action (default copyMsg=off, so the action queue holds the same smsg_t via
# MsgAddRef) while the continuing ruleset runs a second turbo mmnormalize
# action on it. The second normalization turns the first snapshot into the
# JSON tree and merges its own fields into that tree, while the action worker
# may still be inside the $!num property getter. Under ThreadSanitizer an
# unsynchronized getter reports a race with this change; under
# AddressSanitizer it can read freed memory. Gating the getter lock on
# iRefCount == 1 is not enough: an acquire load of the refcount is not a
# happens-before with the locked change, and TSan still reports the race. The getter must take pMsg->mut
# for the slot load and the copy. The post-fix oracle is: no sanitizer
# report, every sequence number present in the shared-action output, and
# every sequence number present in the direct output written after the
# second normalization. Both rules extract the same num value, so the
# shared reader's per-record value is deterministic whether it reads the
# snapshot or the merged tree.
# The rules do not begin with the space in front of "msgnum": the turbo parser of
# liblognorm 2.1.0 declines such a rule and the standard parser takes over, so
# the test would not reach the turbo code.
. ${srcdir:=.}/diag.sh init
require_plugin imtcp
require_plugin mmnormalize

export NUMMESSAGES="${NUMMESSAGES:-5000}"
TSAN_LOG="$PWD/$RSYSLOG_DYNNAME.tsan"
export TSAN_OPTIONS="${TSAN_OPTIONS:+$TSAN_OPTIONS:}log_path=$TSAN_LOG"
# Keep the live symbolizer off: Clang 21 can block inside it on a dlopen'ed
# module (see mmnormalize-turbo-hup-tsan.sh). Raw offsets stay deterministic.
if [[ "$TSAN_OPTIONS" != *"symbolize="* ]]; then
	export TSAN_OPTIONS="$TSAN_OPTIONS:symbolize=0"
fi

generate_conf
add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
module(load="../plugins/mmnormalize/.libs/mmnormalize")

main_queue(
	queue.type="FixedArray"
	queue.size="20000"
	queue.workerThreads="4"
	queue.workerThreadMinimumMessages="1"
	queue.dequeueBatchSize="1"
)

input(type="imtcp" port="0"
	listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port"
	ruleset="normalize")

template(name="num" type="string" string="%$!num%\n")

ruleset(name="normalize") {
	action(type="mmnormalize" turbo="on"
		rule="rule=:%-:char-to:g%gnum:%num:number%:")
	# shared by reference with the action queue worker, which reads $!num
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="num"
		action.copyMsg="off"
		queue.type="LinkedList" queue.workerThreads="4"
		queue.dequeueBatchSize="1" queue.workerThreadMinimumMessages="1"
		flushOnTXEnd="on")
	# second normalization: merges its fields into the tree of the first one
	action(type="mmnormalize" turbo="on"
		rule="rule=:%-:char-to:g%gnum:%num:char-to:\\x3a%:")
	# script-level read of the field after the overwrite
	if $!num == "" then {
		action(type="omfile" file="'$RSYSLOG_DYNNAME'.empty.log" template="num")
	}
	action(type="omfile" file="'$RSYSLOG2_OUT_LOG'" template="num")
}
'

dump_tsan_report() {
	if [ -n "${TSAN_REPORT:-}" ] && [ -s "$TSAN_REPORT" ]; then
		printf 'ThreadSanitizer report from rsyslogd:\n'
		cat "$TSAN_REPORT"
	fi
}

startup
# imdiag can be ready before the daemon publishes its PID. An empty
# suffix would silently miss the report written to log_path.<pid>.
wait_rsyslog_instance_pid
TSAN_REPORT="$TSAN_LOG.$(cat "$RSYSLOG_PIDBASE.pid")" || error_exit 1
trap dump_tsan_report EXIT
tcpflood -m"$NUMMESSAGES"
# A completed send can leave bytes in the TCP receive buffer. Wait for
# the first output stream and still check every stream after shutdown.
wait_file_lines "$RSYSLOG_OUT_LOG" "$NUMMESSAGES"
shutdown_when_empty
wait_shutdown
if [ -s "$TSAN_REPORT" ]; then
	printf 'ThreadSanitizer report detected\n'
	error_exit 1
fi
if [ -s "$RSYSLOG_DYNNAME.empty.log" ]; then
	printf 'second normalization lost $!num for %s records\n' \
		"$(wc -l < "$RSYSLOG_DYNNAME.empty.log")"
	error_exit 1
fi
seq_check 0 $((NUMMESSAGES - 1))
seq_check2 0 $((NUMMESSAGES - 1))
exit_test
