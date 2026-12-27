#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Added 2024-02-19 by rgerhards. Released under ASL 2.0
# Verify that a single omfwd pool member resumes after two forced TCP
# disconnects. TCP can accept writes that the closing peer never reads.
# Bound the backlog during each outage so a fast flush into the second
# disconnect cannot lose an entire retry interval of traffic (issue #6308).
# Require both listener restarts, actual delivery on each new connection
# and the final ID. Check the original loss budget with duplicates allowed.
# Gate listen() on a failed connect. Require ID 0 by itself on startup,
# then the refused ID and the 24 queued IDs before each next phase.
# Stderr is only a release signal for the non-listening receiver.
# A suspended synchronous action blocks configured internal-log output.
# Drive a stale socket one record at a time until a reconnect fails.
# This identifies the one record that must be retried on each reconnect,
# independently of stale writes accepted by TCP. Also require delivery of
# 24 more IDs queued during that outage, even within the loss allowance.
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
	cat "$receiver_log" "$sender_log"
}
sender_log="$RSYSLOG_DYNNAME.sender.stderr"
listen_release="$RSYSLOG_DYNNAME.listen-release"
start_minitcpsrvr "$RSYSLOG_OUT_LOG" 1 "$listen_release" 2>"$receiver_log"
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
startup 2>"$sender_log"

count_gates() {
	grep -Fc 'minitcpsrv waits for listen release file ' "$receiver_log"
}
count_refusals() {
	grep -Fc "cannot connect to 127.0.0.1:$MINITCPSRVR_PORT1 " "$sender_log"
}
count_restarts() {
	grep -Fxc 'minitcpsrv: reactivated' "$receiver_log"
}

next_id=0
send_records() {
	injectmsg "$next_id" "$1"
	next_id=$((next_id + $1))
}

# Only ID 0 can cause this connection attempt. A sender that drops
# failed transactions has nothing else to forward after listen().
send_records 1
wait_file_lines --count-function count_refusals "$sender_log" 1
: > "$listen_release"
wait_content '^00000000$' "$RSYSLOG_OUT_LOG"

# imdiag counts a dequeued batch until retirement. Check the failure
# log *after* reading the size so a just-failed transaction cannot be
# mistaken for a successful final write to the stale TCP session.
probe_complete() {
	local response
	response=$(get_mainqueuesize) || { echo 0; return; }
	if [ "$(count_refusals)" -gt "$refusals" ] || [ "${response##* }" = 0 ]; then
		echo 1
	else
		echo 0
	fi
}

count_offline_ids() {
	awk -v lo="$probe_id" -v hi="$next_id" '
		/^[0-9]+$/ && $1 + 0 >= lo && $1 + 0 < hi { seen[$1 + 0] = 1 }
		END { for (id in seen) ++n; print n + 0 }
	' "$RSYSLOG_OUT_LOG"
}

session_start=0
for cycle in 1 2; do
	# The receiver drops after 900 bytes (100 nine-byte lines).
	# Account for what it has already read on this connection, so no
	# other ID can still be in flight when we probe the closed socket.
	wait_queueempty
	rm -f "$listen_release"
	remaining=$((100 + session_start - $(wc -l < "$RSYSLOG_OUT_LOG")))
	if [ "$remaining" -le 0 ]; then
		echo "unexpected early disconnect"
		error_exit 1
	fi
	send_records "$remaining"
	wait_file_lines --count-function count_gates "$receiver_log" "$((cycle + 1))"
	wait_queueempty
	session_start=$(wc -l < "$RSYSLOG_OUT_LOG")
	refusals=$(count_refusals)
	# If TCP accepted the previous write despite the close, advance
	# only after the transaction retired. Bound even stale writes by
	# 25 attempts per outage to leave a bounded failure path.
	for ((attempt=0; attempt<25; ++attempt)); do
		probe_id=$next_id
		send_records 1
		wait_file_lines --count-function probe_complete "$sender_log" 1
		if [ "$(count_refusals)" -gt "$refusals" ]; then
			break
		fi
	done
	if [ "$(count_refusals)" -le "$refusals" ]; then
		echo "no failed reconnect during outage $cycle"
		error_exit 1
	fi
	# Keep a backlog as well as the refused transaction. No part of
	# this range may be charged against the TCP stale-write allowance.
	send_records 24
	: > "$listen_release"
	wait_file_lines --count-function count_restarts "$receiver_log" "$cycle"
	wait_file_lines --count-function count_offline_ids "$RSYSLOG_OUT_LOG" 25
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
cat "$receiver_log" "$sender_log"
if [ "$receiver_status" -ne 0 ]; then
	echo "FAIL: minitcpsrv exited with status $receiver_status"
	error_exit 1
fi
content_count_check 'minitcpsrv: simulating died client' 2 "$receiver_log"
content_count_check 'minitcpsrv: reactivated' 2 "$receiver_log"
seq_check 0 "$last_id" -m"$OMFWD_RETRY_MAX_LOSS"
exit_test
