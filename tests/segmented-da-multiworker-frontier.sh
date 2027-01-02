#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
#
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
#
# Seed a pure segmented queue, crash it with twelve uncommitted events, then
# reopen that store as an automatic segmented DA child with three one-record
# workers. One worker is held in event 0 and another holds event 1 for two
# seconds, so the third must emit event 2. State inspection proves the durable
# frontier stays behind the held batch and then crosses the already completed
# suffix. A 750 ms wait beyond the 500 ms idle timeout proves an in-flight
# batch prevents store cleanup. Sorted exact output is the loss/duplicate
# oracle because worker output order is not otherwise constrained.
# Event 0 is held at a barrier, not by a sleep: it goes to an omtesting
# file_barrier action, which blocks until the test writes to a FIFO. The test
# does that after the cleanup check and the blocked-state inspection have
# passed, so a slow inspector cannot race the end of the hold. The test first
# waits until the barrier holds event 0 and event 2 is in the output. Apart
# from the 750 ms above, all waits are bounded by the testbench timeout.
. ${srcdir:=.}/diag.sh init
check_command_available python3
require_plugin omtesting
export NUMMESSAGES=12
SPOOL_DIR="$PWD/${RSYSLOG_DYNNAME}.spool"
BLOCKED_FILE="$PWD/${RSYSLOG_DYNNAME}.missing/output.log"

# Barrier for event 0: the omtesting file_barrier action writes the "entered"
# file and then blocks reading the release FIFO, so the worker that submits
# event 0 stays inside that batch until the test writes to the FIFO. The test
# keeps the FIFO open for reading and writing. So the action's open never
# waits for a peer, a release written before the action gets there is not
# lost, and when the test ends the action's read ends too. Every failure exit
# releases the barrier.
ENTER_FILE="$PWD/${RSYSLOG_DYNNAME}.entered"
RELEASE_FIFO="$PWD/${RSYSLOG_DYNNAME}.release"
mkfifo "$RELEASE_FIFO"
exec {release_fd}<>"$RELEASE_FIFO"
test_error_exit_handler() {
	printf 'release\n' >&"$release_fd" || true
}

write_seed_conf() {
	generate_conf
	add_conf '
global(workDirectory="'"$SPOOL_DIR"'")
main_queue(queue.type="segmentedDisk" queue.filename="mainq"
	queue.dequeueBatchSize="1" queue.saveOnShutdown="on")
:msg, contains, "msgnum:" action(type="omfile" file="'"$BLOCKED_FILE"'"
	createDirs="off" action.resumeRetryCount="-1")
'
}

write_da_conf() {
	generate_conf
	add_conf '
module(load="../plugins/omtesting/.libs/omtesting")
global(workDirectory="'"$SPOOL_DIR"'")
main_queue(queue.type="LinkedList" queue.filename="mainq"
	queue.size="50" queue.highWatermark="10" queue.lowWatermark="5"
	queue.dequeueBatchSize="1" queue.workerThreads="3"
	queue.workerThreadMinimumMessages="1" queue.checkpointInterval="1"
	queue.diskQueueType="auto" queue.diskQueueIdleTimeout="500")
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
:msg, contains, "msgnum:00000000:" :omtesting:file_barrier '"$ENTER_FILE"' '"$RELEASE_FIFO"'
:msg, contains, "msgnum:00000001:" :omtesting:sleep 2 0
if ($msg contains "msgnum:") then
	action(type="omfile" file="'"$RSYSLOG_OUT_LOG"'" template="outfmt")
'
}

write_seed_conf
startup
injectmsg
state_deadline=$((SECONDS + 30))
while [ ! -s "$SPOOL_DIR/mainq.segq/state" ]; do
	[ "$SECONDS" -lt "$state_deadline" ] || error_exit 1 "seed segmented state was not created"
	./msleep 25
done
wait_rsyslog_instance_pid ""
. "$srcdir/diag.sh" kill-immediate
wait_shutdown

python3 "$srcdir/segdisk-inspect.py" "$SPOOL_DIR/mainq.segq" >"${RSYSLOG_DYNNAME}.frontier-baseline.json"
baseline_sequence=$(python3 -c 'import json,sys; d=json.load(open(sys.argv[1])); print(max(s["committed_sequence"] for s in d["state_slots"] if s["valid"]))' \
	"${RSYSLOG_DYNNAME}.frontier-baseline.json")
held_sequence=$(python3 -c 'import json,sys; d=json.load(open(sys.argv[1])); print(min(r["local_sequence"] for s in d["segments"] for r in s["records"] if r["message_number"] == 0))' \
	"${RSYSLOG_DYNNAME}.frontier-baseline.json")

write_da_conf
startup
wait_file_lines "$ENTER_FILE" 1
wait_content '00000002' "$RSYSLOG_OUT_LOG"
check_not_present '00000000' "$RSYSLOG_OUT_LOG"
./msleep 750
[ -d "$SPOOL_DIR/mainq.segq" ] ||
	error_exit 1 "idle cleanup removed the store while the first batch was in flight"
python3 "$srcdir/segdisk-inspect.py" "$SPOOL_DIR/mainq.segq" >"${RSYSLOG_DYNNAME}.frontier-blocked.json"
blocked_sequence=$(python3 -c 'import json,sys; d=json.load(open(sys.argv[1])); print(max(s["committed_sequence"] for s in d["state_slots"] if s["valid"]))' \
	"${RSYSLOG_DYNNAME}.frontier-blocked.json")
if [ "$blocked_sequence" -ne $((held_sequence - 1)) ]; then
	printf 'FAIL: DA durable frontier crossed delayed first batch: sequence=%s held=%s baseline=%s\n' \
		"$blocked_sequence" "$held_sequence" "$baseline_sequence"
	error_exit 1
fi
# the inspection is complete: let the held batch finish
check_not_present '00000000' "$RSYSLOG_OUT_LOG"
printf 'release\n' >&"$release_fd"

wait_file_lines "$RSYSLOG_OUT_LOG" "$NUMMESSAGES"
python3 "$srcdir/segdisk-inspect.py" "$SPOOL_DIR/mainq.segq" >"${RSYSLOG_DYNNAME}.frontier-complete.json"
complete_sequence=$(python3 -c 'import json,sys; d=json.load(open(sys.argv[1])); print(max(s["committed_sequence"] for s in d["state_slots"] if s["valid"]))' \
	"${RSYSLOG_DYNNAME}.frontier-complete.json")
if [ "$complete_sequence" -lt $((held_sequence + NUMMESSAGES - 1)) ]; then
	printf 'FAIL: DA durable frontier did not cross completed suffix: sequence=%s held=%s\n' \
		"$complete_sequence" "$held_sequence"
	error_exit 1
fi

cleanup_deadline=$((SECONDS + 30))
while [ -e "$SPOOL_DIR/mainq.segq" ]; do
	[ "$SECONDS" -lt "$cleanup_deadline" ] ||
		error_exit 1 "idle cleanup did not dematerialize the drained DA store"
	./msleep 25
done
shutdown_when_empty
wait_shutdown
$RS_SORTCMD "$RSYSLOG_OUT_LOG" >"${RSYSLOG_DYNNAME}.sorted"
seq -f '%08g' 0 11 >"${RSYSLOG_DYNNAME}.expected"
cmp_exact_file "${RSYSLOG_DYNNAME}.expected" "${RSYSLOG_DYNNAME}.sorted"
rm -rf "$SPOOL_DIR"
exec {release_fd}>&-
rm -f "$ENTER_FILE" "$RELEASE_FIFO"
exit_test
