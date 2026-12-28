#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Shared deterministic crash-point driver. Phase one acknowledges a known
# multi-segment backlog while the first worker is delayed, arms one imdiag
# point, and requires SIGKILL-style termination. Restart must recover the full
# acknowledged sequence; duplicates are allowed by checkpoint replay. The
# post-unlink oracle polls durable state because output becomes visible before
# the completing worker finishes the pending-delete state transaction.
# None of the crash points loses a segment, so the recovery run must not
# report one as missing. rsyslogd's own messages are written by a configured
# omfile action to a separate diagnostics file, which is checked for that
# report after the synchronized shutdown.
. ${srcdir:=.}/diag.sh init
check_command_available python3
require_plugin omtesting
: "${SEGDISK_FAULT_POINT:?SEGDISK_FAULT_POINT is required}"
: "${SEGDISK_FAULT_REPEATS:=1}"
export NUMMESSAGES=400
SPOOL_DIR="$PWD/${RSYSLOG_DYNNAME}.spool"
DIAG_LOG="$PWD/${RSYSLOG_DYNNAME}.diag.log"

write_conf() {
	generate_conf
	add_conf '
module(load="../plugins/omtesting/.libs/omtesting")
global(workDirectory="'$SPOOL_DIR'")
main_queue(queue.type="segmentedDisk" queue.filename="mainq"
	queue.maxFileSize="1k" queue.dequeueBatchSize="1"
	queue.workerThreads="1" queue.checkpointInterval="1"
	queue.saveOnShutdown="on")
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
'"$1"'
if ($msg contains "msgnum:") then
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
if ($syslogtag startswith "rsyslogd") then
	action(type="omfile" file="'$DIAG_LOG'")
'
}

write_conf ':omtesting:sleep 10 0'
startup
injectmsg 0 "$NUMMESSAGES"

crash_once() {
	set_segmented_disk_fault "$SEGDISK_FAULT_POINT"
	export RSTB_EXPECT_NO_PROPER_TERMINATION=YES
	crashed_pid=$(getpid)
	case "$SEGDISK_FAULT_POINT" in
	reservation-published|segment-created|seal-written|seal-renamed)
		printf -v trigger 'trigger-%0900d' 0
		printf 'injectmsg literal %s\ninjectmsg literal %s\n' "$trigger" "$trigger" |
			$TESTTOOL_DIR/diagtalker -p"$IMDIAG_PORT" >/dev/null 2>&1 || true
		;;
	esac
	# A pre-delete fault is reached only after the oldest segment drains. Allow
	# two minutes so sanitizer builds running several crash tests concurrently
	# can reach the hook; successful runs exit this loop as soon as SIGKILL is
	# observed, so the larger ceiling does not delay the normal oracle.
	for _ in {1..1200}; do
		if ! kill -0 "$crashed_pid" 2>/dev/null; then
			break
		fi
		$TESTTOOL_DIR/msleep 100
	done
	if kill -0 "$crashed_pid" 2>/dev/null; then
		echo "FAIL: segmentedDisk fault point $SEGDISK_FAULT_POINT did not terminate rsyslogd"
		error_exit 1
	fi
	wait "$crashed_pid" 2>/dev/null || true
	rm -f "$RSYSLOG_PIDBASE.pid"
}

crash_once
for ((repeat = 2; repeat <= SEGDISK_FAULT_REPEATS; ++repeat)); do
	write_conf ':omtesting:sleep 10 0'
	startup
	crash_once
done

# Optional SEGDISK_EMPTY_ACTIVE_SUFFIX (open or recover): after the last crash
# an empty file with that suffix is created for the reserved active segment,
# as a power loss leaves it when the file exists but its header never reached
# the disk. Only meaningful with the reservation-published point, where no
# file exists for that ID. Recovery must deliver the full sequence, and the
# reader must get past the empty file: the store removes it once the commit
# position has passed it, so the test polls, bounded by TB_TEST_TIMEOUT, until
# no file is left for that ID. A reader that stalls on the file never removes
# it and reports "could not validate segment metadata" without pause, which
# fills the log and the queue quickly. To end such a run at once, the
# recovery instance's stderr goes to a file and the poll also stops when that
# report shows up there; the instance is then killed. That stderr check is
# an early abort only. The oracle is the removed file and the sequence.
if [ -n "${SEGDISK_EMPTY_ACTIVE_SUFFIX:-}" ]; then
	python3 "$srcdir/segdisk-inspect.py" "$SPOOL_DIR/mainq.segq" >"${RSYSLOG_DYNNAME}.crashed.json"
	active_id=$(python3 -c 'import json,sys; d=json.load(open(sys.argv[1])); print(max((s for s in d["state_slots"] if s["valid"]), key=lambda s: s["generation"])["active_segment"])' \
		"${RSYSLOG_DYNNAME}.crashed.json")
	printf -v active_base '%s/mainq.segq/segment-%020d' "$SPOOL_DIR" "$active_id"
	if ls "$active_base".* >/dev/null 2>&1; then
		echo "FAIL: setup: the reserved active segment $active_id already has a file"
		ls -l "$active_base".*
		error_exit 1
	fi
	: > "$active_base.$SEGDISK_EMPTY_ACTIVE_SUFFIX"
	echo "created empty $active_base.$SEGDISK_EMPTY_ACTIVE_SUFFIX"
	RECOVERY_STDERR="$PWD/${RSYSLOG_DYNNAME}.recovery.stderr"
	export RS_REDIR=">>$RECOVERY_STDERR 2>&1"
fi

write_conf '# no delay after crash'
export QUEUE_EMPTY_CHECK_FUNC=wait_seq_check_dupes
wait_seq_check_dupes() {
	wait_seq_check 0 $((NUMMESSAGES - 1)) -d
}

wait_pending_delete_cleared() {
	local state_file="${RSYSLOG_DYNNAME}.post-unlink.json"
	for _ in {1..300}; do
		if python3 "$srcdir/segdisk-inspect.py" "$SPOOL_DIR/mainq.segq" >"$state_file" 2>/dev/null && python3 -c '
import json, sys
d = json.load(open(sys.argv[1], encoding="utf-8"))
slots = [s for s in d["state_slots"] if s["valid"]]
newest = max(slots, key=lambda s: s["generation"])
assert newest["delete_first"] == 0 and newest["delete_last"] == 0
assert not [s for s in d["segments"] if s["id"] < newest["first_live_segment"]]
' "$state_file" 2>/dev/null; then
			return 0
		fi
		$TESTTOOL_DIR/msleep 100
	done
	echo "FAIL: segmentedDisk pending deletion did not clear after recovery"
	cat "$state_file"
	return 1
}

startup
if [ -n "${SEGDISK_EMPTY_ACTIVE_SUFFIX:-}" ]; then
	deadline=$(( $(date +%s) + TB_TEST_TIMEOUT ))
	while ls "$active_base".* >/dev/null 2>&1; do
		if grep -q 'could not validate segment metadata' "$RECOVERY_STDERR" 2>/dev/null ||
		   [ "$(date +%s)" -ge "$deadline" ]; then
			kill -9 "$(getpid)"
			echo "FAIL: the reader did not get past the empty segment file:"
			ls -l "$active_base".*
			grep 'segmentedDisk' "$RECOVERY_STDERR" | head -5
			error_exit 1
		fi
		$TESTTOOL_DIR/msleep 100
	done
	wait_seq_check 0 $((NUMMESSAGES - 1)) -d
fi
if [ "$SEGDISK_FAULT_POINT" = segment-unlinked ]; then
	# The crash occurs after unlink but before pending-delete state can be
	# cleared. Output can become visible before the worker completes its batch,
	# so poll the exact durable state/file invariant rather than sampling the
	# legitimate in-progress transaction. The 30-second retry window bounds a real
	# cleanup failure while tolerating loaded CI runners. This runs before clean
	# shutdown so spool removal cannot hide a missed cleanup retry.
	wait_seq_check 0 $((NUMMESSAGES - 1)) -d
	wait_pending_delete_cleared || error_exit 1
fi
shutdown_when_empty
wait_shutdown
if [ ! -s "$DIAG_LOG" ]; then
	echo "FAIL: no rsyslogd message reached the diagnostics file $DIAG_LOG"
	error_exit 1
fi
check_not_present 'is missing during lazy dequeue' "$DIAG_LOG"
seq_check 0 $((NUMMESSAGES - 1)) -d
rm -rf "$SPOOL_DIR"
exit_test
