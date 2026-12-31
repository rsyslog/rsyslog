#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
#
# Check that a message whose record exceeds the 128 MiB segmentedDisk record
# limit cannot block the save-on-shutdown run of a disk-assisted queue.
# Message 1 gets a $! variable that encodes to about 132 MiB of JSON text and
# waits, together with messages 0 and 2, in the memory part of a suspended
# action's queue when rsyslogd is stopped. The oracle: rsyslogd terminates
# (before the fix the DA worker retried the unstorable message forever, which
# the testbench hang protection turns into a failure), it reports the
# discarded message, and after a restart with the destination available
# exactly messages 0 and 2 are delivered.
. ${srcdir:=.}/diag.sh init
SPOOL_DIR="${RSYSLOG_DYNNAME}.spool"
OUTPUT_DIR="$PWD/${RSYSLOG_DYNNAME}.missing"
OUTPUT_FILE="$OUTPUT_DIR/output.log"
RSYSLOGD_LOG="${RSYSLOG_DYNNAME}.rsyslog.log"
export RS_REDIR=">>$RSYSLOGD_LOG 2>&1"

# A control character takes six bytes in the stored JSON text ("\u0001").
# 11 of them, doubled 21 times, are 23068672 bytes in memory and 138412032
# bytes in the record, which is above the limit of 134217728.
grow_big=
for _ in $(seq 21); do
	grow_big="$grow_big
	set \$!big = \$!big & \$!big;"
done

generate_conf
add_conf '
global(workDirectory="'"$SPOOL_DIR"'")
main_queue(queue.type="Direct")
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
if $msg contains "msgnum:00000001:" then {
	set $!big = "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01";'"$grow_big"'
}
:msg, contains, "msgnum:" action(type="omfile" file="'"$OUTPUT_FILE"'" template="outfmt"
	createDirs="off" action.resumeRetryCount="-1" action.resumeInterval="1"
	queue.type="LinkedList" queue.filename="oversizeq" queue.saveOnShutdown="on"
	queue.timeoutShutdown="1000" queue.diskQueueIdleTimeout="-1")
'

startup
# The direct main queue makes completion of injectmsg the barrier proving that
# all three messages reached the suspended action queue.
injectmsg 0 3
shutdown_immediate
wait_shutdown
content_check "exceed the record size limit of the disk queue" "$RSYSLOGD_LOG"
[ -s "$SPOOL_DIR/oversizeq.segq/state" ] ||
	error_exit 1 "segmented DA save-on-shutdown did not persist state"

mkdir "$OUTPUT_DIR"
startup
wait_file_lines "$OUTPUT_FILE" 2
shutdown_when_empty
wait_shutdown
if [ "$(sort "$OUTPUT_FILE" | tr '\n' ' ')" != "00000000 00000002 " ]; then
	cat -n "$OUTPUT_FILE"
	error_exit 1 "expected exactly messages 0 and 2 after the restart"
fi
exit_test
