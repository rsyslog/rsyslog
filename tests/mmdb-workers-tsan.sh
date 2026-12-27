#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
#
# Concurrent lookups and HUPs: 4 main queue workers run one mmdblookup
# action while HUPs reopen the database of each worker, from the thread
# that handles the HUP. All messages are queued first, and
# queue.dequeueSlowdown keeps the workers busy for about 5 seconds, so that
# the HUPs are sent while lookups run. The test checks it, and fails
# otherwise: lookups have started before the first HUP (100 output lines)
# and are not finished after the last one (fewer lines than messages).
# The oracle is no ThreadSanitizer report and every message geolocated.
. ${srcdir:=.}/diag.sh init
require_plugin mmdblookup

export NUMMESSAGES="${NUMMESSAGES:-20000}"
HUP_COUNT="${HUP_COUNT:-10}"
TSAN_LOG="$PWD/$RSYSLOG_DYNNAME.tsan"
export TSAN_OPTIONS="${TSAN_OPTIONS:+$TSAN_OPTIONS:}log_path=$TSAN_LOG"
if [[ "$TSAN_OPTIONS" != *"symbolize="* ]]; then
	export TSAN_OPTIONS="$TSAN_OPTIONS:symbolize=0"
fi

generate_conf
add_conf '
module(load="../plugins/mmdblookup/.libs/mmdblookup")

main_queue(
	queue.type="FixedArray"
	queue.size="40000"
	queue.workerThreads="4"
	queue.workerThreadMinimumMessages="1"
	queue.dequeueBatchSize="1"
	queue.dequeueSlowdown="1000"
)

template(name="sequence" type="string" string="%msg:F,58:2%\n")

if $msg contains "msgnum:" then {
	set $!ip = "81.2.69.160";
	action(type="mmdblookup" mmdbfile="'$srcdir'/GeoIP2-City-Test.mmdb" key="$!ip"
		fields=[":cc:!country!iso_code", "!city!names!en"])
	if $!iplocation!cc == "GB" and $!iplocation!city!names!en == "London" then
		action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="sequence" flushOnTXEnd="on")
}'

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
injectmsg 0 "$NUMMESSAGES"
wait_file_lines "$RSYSLOG_OUT_LOG" 100 60
for ((i = 1; i <= HUP_COUNT; ++i)); do
	issue_HUP
done
lines=$(wc -l < "$RSYSLOG_OUT_LOG")
if [ "$lines" -ge "$NUMMESSAGES" ]; then
	printf 'all lookups were done before the last HUP (%s lines), no overlap\n' "$lines"
	error_exit 1
fi
printf '%s of %s lookups done when the last HUP ended\n' "$lines" "$NUMMESSAGES"
wait_file_lines "$RSYSLOG_OUT_LOG" "$NUMMESSAGES" 300
shutdown_when_empty
wait_shutdown
if [ -s "$TSAN_REPORT" ]; then
	printf 'ThreadSanitizer report detected\n'
	error_exit 1
fi
seq_check 0 $((NUMMESSAGES - 1))
exit_test
