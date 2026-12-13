#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check that a failed append leaves no partial record in a segmentedDisk
# segment. The file size limit of the running rsyslogd is lowered with
# prlimit so that the write of one record stops inside the record, as it
# does when the spool file system is full. That record belongs to a message
# without a sequence number. The limit is then lifted and numbered messages
# are appended to the same segment.
# Pass: the failed append leaves the segment size unchanged, and every
# numbered message is delivered exactly once (seq_check). If the partial
# record stays in the file, the reader loses the record boundaries behind it
# and numbered messages are missing.
# This file is part of the rsyslog project, released under ASL 2.0.
. ${srcdir:=.}/diag.sh init
check_command_available prlimit
export NUMMESSAGES=400
SPOOL_DIR="$PWD/${RSYSLOG_DYNNAME}.spool"

generate_conf
add_conf '
global(workDirectory="'"$SPOOL_DIR"'")
main_queue(
	queue.type="segmentedDisk"
	queue.filename="mainq"
	queue.dequeueBatchSize="32"
)

template(name="outfmt" type="string" string="%msg:F,58:2%\n")
if ($msg contains "msgnum:") then
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
startup
injectmsg 0 $((NUMMESSAGES / 2))
wait_file_lines "$RSYSLOG_OUT_LOG" $((NUMMESSAGES / 2))

# A record is a 32-byte header plus the encoded message, which is far larger
# than the 32 bytes that still fit: the write stops inside the payload. The
# output file is much smaller than the segment and stays below the limit.
segment=$(find "$SPOOL_DIR/mainq.segq" -maxdepth 1 -name 'segment-*.open' -type f)
segment_size=$(wc -c < "$segment")
rsyslogd_pid=$(getpid)
old_limit=$(prlimit --pid "$rsyslogd_pid" --fsize --noheadings --output SOFT)
prlimit --pid "$rsyslogd_pid" --fsize=$((segment_size + 64)): \
	|| error_exit 1 "cannot lower the file size limit of rsyslogd"
injectmsg_literal "<167>Mar  1 01:00:00 172.20.245.8 tag this record does not fit into the segment"
new_size=$(wc -c < "$segment")
if [ "$new_size" -ne "$segment_size" ]; then
	echo "FAIL: the failed append changed the segment size from $segment_size to $new_size"
	error_exit 1
fi
prlimit --pid "$rsyslogd_pid" --fsize="$old_limit": \
	|| error_exit 1 "cannot restore the file size limit of rsyslogd"

injectmsg $((NUMMESSAGES / 2)) $((NUMMESSAGES / 2))
wait_file_lines "$RSYSLOG_OUT_LOG" "$NUMMESSAGES"
shutdown_when_empty
wait_shutdown
seq_check
rm -rf "$SPOOL_DIR"
exit_test
