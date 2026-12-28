#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Three one-record workers; the worker that takes batch 1 (event 0) is held
# in it while later batches finish. Later output proves workers continue
# taking work; state inspection must keep the durable frontier before batch 1,
# then advance across the completed suffix when batch 1 finishes. Output
# ordering itself is intentionally unspecified.
# Batch 1 is held at a gate, not by a sleep: event 0 goes to an omprog action
# whose program confirms it only once a release file exists. The test creates
# that file after the blocked-state inspection has passed, so a slow
# inspector cannot race the end of the hold. The test first waits until the
# gate holds event 0 and event 2 is in the output. All waits are bounded by
# the testbench timeout. The test needs omprog and is skipped without it.
. ${srcdir:=.}/diag.sh init
check_command_available python3
require_plugin omprog
export NUMMESSAGES=12
SPOOL_DIR="$PWD/${RSYSLOG_DYNNAME}.spool"

# Gate for event 0: an omprog program (confirmMessages="on") that confirms a
# message only once the release file exists, so the worker that submits
# event 0 stays inside that batch until the test creates the file. The gate
# notes in the "held" file that it holds a message. It gives up after the
# testbench timeout so that it cannot outlive a failed test.
GATE="./$RSYSLOG_DYNNAME.gate.sh"
GATE_RELEASE="$RSYSLOG_DYNNAME.gate.release"
GATE_HELD="$RSYSLOG_DYNNAME.gate.held"
cat > "$GATE" <<'GATE_SCRIPT'
#!/bin/bash
release=$1
held=$2
limit=$3
msleep=$4
echo OK
while read -r _; do
	if [ ! -e "$release" ]; then
		: > "$held"
		end=$(( $(date +%s) + limit ))
		while [ ! -e "$release" ]; do
			if [ "$(date +%s)" -ge "$end" ]; then
				exit 1
			fi
			"$msleep" 50
		done
	fi
	echo OK
done
GATE_SCRIPT
chmod +x "$GATE"

# wait, bounded by the testbench timeout, until the gate holds event 0
wait_gate_held() {
	local deadline=$(( $(date +%s) + TB_TEST_TIMEOUT ))
	while [ ! -e "$GATE_HELD" ]; do
		if [ "$(date +%s)" -ge "$deadline" ]; then
			echo "FAIL: event 0 did not reach the gate"
			error_exit 1
		fi
		$TESTTOOL_DIR/msleep 50
	done
}

generate_conf
add_conf '
module(load="../plugins/omprog/.libs/omprog")
global(workDirectory="'$SPOOL_DIR'")
main_queue(queue.type="segmentedDisk" queue.filename="mainq"
	queue.maxFileSize="16m" queue.dequeueBatchSize="1"
	queue.workerThreads="3" queue.workerThreadMinimumMessages="1"
	queue.checkpointInterval="1")
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
if ($msg contains "msgnum:00000000:") then
	action(type="omprog" confirmMessages="on"
		confirmTimeout="'$(( (TB_TEST_TIMEOUT + 60) * 1000 ))'"
		binary="'$GATE' '$GATE_RELEASE' '$GATE_HELD' '$TB_TEST_TIMEOUT' '$TESTTOOL_DIR'/msleep")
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
wait_gate_held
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
: > "$GATE_RELEASE"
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
exit_test
