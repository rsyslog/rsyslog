#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A segmentedDisk queue must stop reading at a segment whose header is
# invalid. It must neither skip the segment nor retry it without end.
#
# Setup: a ruleset queue of type segmentedDisk is filled with 1200 messages
# while its action is held, and rsyslogd is killed. The header of a sealed
# segment in the middle of the backlog is then overwritten. The queue is a
# ruleset queue so that rsyslogd's own messages, which go through the main
# queue, still reach a configured diagnostics file after the halt.
#
# Stimulus: rsyslogd is started again and drains the queue up to the damaged
# segment.
#
# Oracle:
# - every message stored before the damaged segment is delivered, and none
#   from the damaged segment or from a later one;
# - the diagnostics file holds the halt report exactly once, and the report
#   from the header check exactly once (a reader that retries would repeat
#   it);
# - this still holds after an observation window of two seconds. Nothing
#   signals "no further attempt", so this one wait is a fixed time. A reader
#   that retries does so many times per second;
# - rsyslogd terminates when asked to;
# - after shutdown the damaged file is byte for byte unchanged, and every
#   sealed segment behind it is still there;
# - the held records are not lost: after an offline salvage repair with
#   rsyslog-segqueue a third run delivers the complete sequence 0..1199.
#   Duplicates are allowed there, because the repair makes every recovered
#   record pending again.
#
# The poll for the halt report is bounded by TB_TEST_TIMEOUT. It ends early,
# as a failure, when the header check report shows up a second time. That is
# only there to stop a regressed rsyslogd before it fills the disk.
. ${srcdir:=.}/diag.sh init
check_command_available python3
python3 -c 'import sys; sys.exit(sys.version_info < (3, 6))' >/dev/null 2>&1 || {
	echo "python3 >= 3.6 not available - skipping"
	exit 77
}
require_plugin omtesting
export NUMMESSAGES=1200
SPOOL_DIR="$PWD/${RSYSLOG_DYNNAME}.spool"
QUEUE_DIR="$SPOOL_DIR/heldq.segq"
DIAG_LOG="$PWD/${RSYSLOG_DYNNAME}.diag.log"
HALT_REPORT='has invalid metadata; reading from this queue is halted'
CHECK_REPORT='could not validate segment metadata'

write_conf() {
	generate_conf
	add_conf '
module(load="../plugins/omtesting/.libs/omtesting")
global(workDirectory="'$SPOOL_DIR'")
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
ruleset(name="held" queue.type="segmentedDisk" queue.filename="heldq"
	queue.maxFileSize="8k" queue.dequeueBatchSize="32"
	queue.saveOnShutdown="on") {
	'"$1"'
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
if ($msg contains "msgnum:") then {
	call held
} else if ($syslogtag startswith "rsyslogd") then {
	action(type="omfile" file="'$DIAG_LOG'")
}
'
}

fail_and_kill() {
	echo "FAIL: $1"
	kill -9 "$(cat "$RSYSLOG_PIDBASE.pid")" 2>/dev/null
	error_exit 1
}

# $1: point in time, for the failure message
check_halted() {
	local n
	n=$(grep -c "$HALT_REPORT" "$DIAG_LOG")
	[ "$n" -eq 1 ] || fail_and_kill "$1: halt report found $n times, expected once"
	n=$(grep -c "$CHECK_REPORT" "$DIAG_LOG")
	[ "$n" -eq 1 ] || fail_and_kill "$1: header check report found $n times, expected once"
	if awk -v first="$first_held" '$1 + 0 >= first { found = 1 } END { exit !found }' "$RSYSLOG_OUT_LOG"; then
		fail_and_kill "$1: a message from the damaged segment or a later one was delivered"
	fi
}

write_conf ':omtesting:sleep 10 0'
startup
wait_rsyslog_instance_pid
injectmsg
# imdiag's queue-empty check also counts the held ruleset queue, so it cannot
# tell when the main queue has passed everything on. The store itself can:
# wait until it holds all records. The held action completes at most one
# batch in this time, and a batch stays on disk until it is committed.
fill_deadline=$(( SECONDS + TB_TEST_TIMEOUT ))
until [ "$(python3 "$srcdir/segdisk-inspect.py" "$QUEUE_DIR" 2>/dev/null |
	python3 -c 'import json, sys; print(json.load(sys.stdin)["record_count"])' 2>/dev/null)" = "$NUMMESSAGES" ]; do
	if (( SECONDS >= fill_deadline )); then
		fail_and_kill "the queue did not take all $NUMMESSAGES messages within $TB_TEST_TIMEOUT seconds"
	fi
	$TESTTOOL_DIR/msleep 100
done
. "$srcdir/diag.sh" kill-immediate
wait_shutdown
# The held action may have written the record it was working on. Only the
# second run is judged.
rm -f "$RSYSLOG_OUT_LOG" "$DIAG_LOG"

python3 "$srcdir/segdisk-inspect.py" "$QUEUE_DIR" >"${RSYSLOG_DYNNAME}.before.json"
read -r bad_id first_held bad_path < <(python3 -c '
import json, sys
segments = [s for s in json.load(open(sys.argv[1]))["segments"] if s["sealed"]]
bad = segments[len(segments) // 2]
print(bad["id"], bad["records"][0]["message_number"], bad["path"])' "${RSYSLOG_DYNNAME}.before.json")
if [ -z "$bad_path" ] || [ "$first_held" -lt 1 ]; then
	echo "FAIL: no usable sealed segment in the middle of the backlog"
	error_exit 1
fi
python3 -c '
import json, sys
for s in json.load(open(sys.argv[1]))["segments"]:
    if s["sealed"] and s["id"] > int(sys.argv[2]):
        print(s["path"])' "${RSYSLOG_DYNNAME}.before.json" "$bad_id" >"${RSYSLOG_DYNNAME}.later-segments"
python3 "$srcdir/segdisk-inspect.py" "$QUEUE_DIR" --corrupt-segment-header "$bad_id" \
	>"${RSYSLOG_DYNNAME}.corrupt.json"
cp "$bad_path" "${RSYSLOG_DYNNAME}.damaged-segment"

write_conf '# no delay in the second run'
startup
wait_rsyslog_instance_pid
halt_deadline=$(( SECONDS + TB_TEST_TIMEOUT ))
until grep -q "$HALT_REPORT" "$DIAG_LOG" 2>/dev/null; do
	if [ "$(grep -c "$CHECK_REPORT" "$DIAG_LOG" 2>/dev/null)" -gt 1 ]; then
		fail_and_kill "the reader retries the damaged segment instead of halting"
	fi
	if (( SECONDS >= halt_deadline )); then
		fail_and_kill "no halt report within $TB_TEST_TIMEOUT seconds"
	fi
	$TESTTOOL_DIR/msleep 100
done
wait_content "$(printf '%08d' $((first_held - 1)))"
check_halted "right after the halt"
sleep 2 # observation window for a repeated attempt, see header
check_halted "two seconds after the halt"

shutdown_immediate
wait_shutdown

if ! cmp -s "$bad_path" "${RSYSLOG_DYNNAME}.damaged-segment"; then
	echo "FAIL: the damaged segment $bad_path was removed or changed"
	error_exit 1
fi
while read -r later; do
	if [ ! -f "$later" ]; then
		echo "FAIL: segment $later behind the damaged one is gone"
		error_exit 1
	fi
done <"${RSYSLOG_DYNNAME}.later-segments"
seq_check 0 $((first_held - 1))

if ! python3 "$srcdir/../tools/rsyslog-segqueue" repair "$QUEUE_DIR" --mode salvage --apply --offline; then
	echo "FAIL: offline salvage repair of the halted queue failed"
	error_exit 1
fi
startup
wait_seq_check 0 $((NUMMESSAGES - 1)) -d
shutdown_when_empty
wait_shutdown
seq_check 0 $((NUMMESSAGES - 1)) -d
rm -rf "$SPOOL_DIR"
exit_test
