#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Three one-record workers; the worker that takes batch 1 (event 0) is held
# in it while later batches finish. Later output proves workers continue
# taking work; state inspection must keep the durable frontier before batch 1,
# then advance across the completed suffix when batch 1 finishes. Output
# ordering itself is intentionally unspecified.
# Batch 1 is held at a barrier, not by a sleep: event 0 goes to an omtesting
# file_barrier action, which blocks until the test writes to a FIFO. The test
# does that after the blocked-state inspection has passed, so a slow
# inspector cannot race the end of the hold. The test first waits until the
# barrier holds event 0 and event 2 is in the output. All waits are bounded
# by the testbench timeout.
. ${srcdir:=.}/diag.sh init
check_command_available python3
require_plugin omtesting
export NUMMESSAGES=12
SPOOL_DIR="$PWD/${RSYSLOG_DYNNAME}.spool"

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

generate_conf
add_conf '
module(load="../plugins/omtesting/.libs/omtesting")
global(workDirectory="'$SPOOL_DIR'")
main_queue(queue.type="segmentedDisk" queue.filename="mainq"
	queue.maxFileSize="16m" queue.dequeueBatchSize="1"
	queue.workerThreads="3" queue.workerThreadMinimumMessages="1"
	queue.checkpointInterval="1")
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
:msg, contains, "msgnum:00000000:" :omtesting:file_barrier '"$ENTER_FILE"' '"$RELEASE_FIFO"'
if ($msg contains "msgnum:") then
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'

startup
wait_queueempty
python3 "$srcdir/segdisk-inspect.py" "$SPOOL_DIR/mainq.segq" >"${RSYSLOG_DYNNAME}.frontier-baseline.json"
baseline_sequence=$(python3 -c 'import json,sys; d=json.load(open(sys.argv[1])); print(max(s["committed_sequence"] for s in d["state_slots"] if s["valid"]))' \
	"${RSYSLOG_DYNNAME}.frontier-baseline.json")
injectmsg 0 1
$TESTTOOL_DIR/msleep 100
injectmsg 1 11
wait_file_lines "$ENTER_FILE" 1
wait_content '00000002' "$RSYSLOG_OUT_LOG"
check_not_present '00000000' "$RSYSLOG_OUT_LOG"
python3 "$srcdir/segdisk-inspect.py" "$SPOOL_DIR/mainq.segq" >"${RSYSLOG_DYNNAME}.frontier-blocked.json"
blocked_sequence=$(python3 -c 'import json,sys; d=json.load(open(sys.argv[1])); print(max(s["committed_sequence"] for s in d["state_slots"] if s["valid"]))' \
	"${RSYSLOG_DYNNAME}.frontier-blocked.json")
if [ "$blocked_sequence" -ne "$baseline_sequence" ]; then
	printf 'FAIL: durable frontier crossed delayed first batch: sequence=%s\n' "$blocked_sequence"
	error_exit 1
fi
# the inspection is complete: let batch 1 finish
check_not_present '00000000' "$RSYSLOG_OUT_LOG"
printf 'release\n' >&"$release_fd"
wait_file_lines "$RSYSLOG_OUT_LOG" "$NUMMESSAGES"
python3 "$srcdir/segdisk-inspect.py" "$SPOOL_DIR/mainq.segq" >"${RSYSLOG_DYNNAME}.frontier-complete.json"
complete_sequence=$(python3 -c 'import json,sys; d=json.load(open(sys.argv[1])); print(max(s["committed_sequence"] for s in d["state_slots"] if s["valid"]))' \
	"${RSYSLOG_DYNNAME}.frontier-complete.json")
if [ "$complete_sequence" -lt $((baseline_sequence + NUMMESSAGES)) ]; then
	printf 'FAIL: durable frontier did not advance over completed suffix: sequence=%s\n' "$complete_sequence"
	error_exit 1
fi
shutdown_when_empty
wait_shutdown
$RS_SORTCMD "$RSYSLOG_OUT_LOG" >"${RSYSLOG_DYNNAME}.sorted"
seq -f '%08g' 0 $((NUMMESSAGES - 1)) >"${RSYSLOG_DYNNAME}.expected"
cmp_exact_file "${RSYSLOG_DYNNAME}.expected" "${RSYSLOG_DYNNAME}.sorted"
rm -rf "$SPOOL_DIR"
exec {release_fd}>&-
rm -f "$ENTER_FILE" "$RELEASE_FIFO"
exit_test
