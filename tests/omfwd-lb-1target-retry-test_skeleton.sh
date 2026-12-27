#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Added 2024-02-19 by rgerhards. Released under ASL 2.0
# Verify that a single omfwd pool member resumes after two forced TCP
# disconnects. TCP can accept writes that the closing peer never reads.
# Bound the backlog during each outage so a fast flush into the second
# disconnect cannot lose an entire retry interval of traffic (issue #6308).
# Require both listener restarts, actual delivery on each new connection
# and the final ID. Check the original loss budget with duplicates allowed.
. "${srcdir:=.}/diag.sh" init
skip_platform "SunOS" "This test is currently not supported on solaris due to too-different timing"
generate_conf
if [ "${1:-}" != TargetFail ]; then
	export NUMMESSAGES=20000
	export OMFWD_RETRY_MAX_LOSS=${OMFWD_RETRY_MAX_LOSS:-500}
	export IMDIAG_INJECTMSG_DELAY_MS=${IMDIAG_INJECTMSG_DELAY_MS:-3}
	export MINITCPSRV_EXTRA_OPTS="-D900 -B2 -a -S3"
	OMFWD_RETRY_OPTIONS='extendedConnectionCheck="off"
		pool.resumeInterval="1"
		action.resumeRetryCount="-1" action.resumeInterval="1"'
fi

# Keep minitcpsrv events separate from concurrent rsyslogd diagnostics.
receiver_log="$RSYSLOG_DYNNAME.receiver.log"
test_error_exit_handler() {
	cat "$receiver_log"
}
start_minitcpsrvr "$RSYSLOG_OUT_LOG" 1 2>"$receiver_log"
receiver_pid=$BGPROCESS

add_conf '
$MainMsgQueueTimeoutShutdown 10000
$MainMsgQueueDequeueBatchSize 100

global(allMessagesToStderr="on")

template(name="outfmt" type="string" string="%msg:F,58:2%\n")
module(load="builtin:omfwd" template="outfmt" iobuffer.maxSize="'"$OMFWD_IOBUF_SIZE"'")

if $msg contains "msgnum:" then {
	action(type="omfwd" target=["127.0.0.1"] port="'"$MINITCPSRVR_PORT1"'" protocol="tcp"
		'"$OMFWD_RETRY_OPTIONS"')
}
'
startup

count_drops() {
	grep -Fxc 'minitcpsrv: simulating died client' "$receiver_log"
}
count_restarts() {
	grep -Fxc 'minitcpsrv: reactivated' "$receiver_log"
}

next_id=0
send_records() {
	injectmsg "$next_id" "$1"
	next_id=$((next_id + $1))
}

for cycle in 1 2; do
	# Each eight-digit ID and LF uses nine bytes. A fresh 100 records
	# therefore reach -D900 even if no earlier records survived the close.
	# minitcpsrv finishes a read before dropping, so measure the actual
	# boundary rather than assuming it wrote exactly 100 lines per cycle.
	send_records 100
	wait_file_lines --count-function count_drops "$receiver_log" "$cycle"
	before=$(wc -l < "$RSYSLOG_OUT_LOG")

	# Keep sending as the receiver goes down. Wait for listen() to succeed
	# again before driving a possibly stale connection with fresh IDs.
	# Two groups of 25 per cycle keep the entire disruption phase to 300
	# records, including the 200 needed to trigger the two drops.
	send_records 25
	wait_file_lines --count-function count_restarts "$receiver_log" "$cycle"
	# A first send on a stale socket can appear to succeed. Separate it
	# from the next batch, even when imdiag pacing is disabled.
	send_records 1
	wait_queueempty
	send_records 24
	wait_file_lines "$RSYSLOG_OUT_LOG" "$((before + 1))"
done

send_records "$((NUMMESSAGES - next_id))"
last_id=$((NUMMESSAGES - 1))
wait_file_lines "$RSYSLOG_OUT_LOG" "$((NUMMESSAGES - OMFWD_RETRY_MAX_LOSS))"
# chkseq -m permits a missing suffix. Require the last record separately.
wait_content "^$(printf '%08d' "$last_id")$" "$RSYSLOG_OUT_LOG"
export SEQ_CHECK_OPTIONS=-d
wait_seq_check 0 "$last_id" -m"$OMFWD_RETRY_MAX_LOSS"
shutdown_when_empty
wait_shutdown

# minitcpsrv exits on EOF after the last connection. Join it before the
# final check so a receiver error or late write cannot escape the oracle.
wait_pid_termination "$receiver_pid"
wait "$receiver_pid"
receiver_status=$?
unset MINITCPSRVR_PIDS  # This test's only receiver has already been reaped.
cat "$receiver_log"
if [ "$receiver_status" -ne 0 ]; then
	echo "FAIL: minitcpsrv exited with status $receiver_status"
	error_exit 1
fi
content_count_check 'minitcpsrv: simulating died client' 2 "$receiver_log"
content_count_check 'minitcpsrv: reactivated' 2 "$receiver_log"
seq_check 0 "$last_id" -m"$OMFWD_RETRY_MAX_LOSS"
exit_test
