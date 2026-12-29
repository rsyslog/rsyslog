#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check that a segmentedDisk queue drops the messages it discards at dequeue
# time (queue.discardSeverity with the queue at or above queue.discardMark)
# from the worker batch. It used to destruct them but leave them in the batch,
# so the consumer processed freed messages.
# A file barrier holds the only main-queue worker on alert ID 0. Meanwhile
# debug IDs 1-3, alert ID 4 and debug ID 5 are admitted below the mark of 6,
# and alert IDs 6-9 raise the queue size to 10. After the release the worker
# dequeues batches of two at queue sizes 9, 7, 5, ...: IDs 1 and 2 form a
# batch that is discarded completely, ID 3 is discarded from a batch that
# keeps ID 4, and from ID 5 on the queue is below the mark.
# The test passes if rsyslogd shuts down cleanly after draining the queue and
# the output file holds exactly the IDs 0 and 4 to 9 in this order. Debug ID 5
# in the output shows that IDs 1-3 were discarded at dequeue, not on enqueue.
# This file is part of the rsyslog project, released under ASL 2.0.
. ${srcdir:=.}/diag.sh init
require_plugin omtesting

ENTRY="$PWD/$RSYSLOG_DYNNAME.entry"
RELEASE="$PWD/$RSYSLOG_DYNNAME.release"
mkfifo "$RELEASE"
exec {release_fd}<>"$RELEASE"

inject_alert() {
	injectmsg_literal "<161>Mar  1 01:00:00 192.0.2.8 tag msgnum:$(printf '%08d' "$1"):"
}

generate_conf
add_conf '
global(processInternalMessages="off" workDirectory="'${RSYSLOG_DYNNAME}'.spool")
module(load="../plugins/omtesting/.libs/omtesting")
main_queue(queue.type="segmentedDisk" queue.filename="mainq" queue.size="16"
	queue.workerThreads="1" queue.dequeueBatchSize="2"
	queue.discardMark="6" queue.discardSeverity="notice")

template(name="outfmt" type="string" string="%msg:F,58:2%\n")
if ($msg contains "msgnum:00000000:") then :omtesting:file_barrier '"$ENTRY"' '"$RELEASE"';outfmt
if ($msg contains "msgnum:") then
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'

startup
inject_alert 0
wait_file_lines "$ENTRY" 1
# injectmsg generates local4.debug messages
injectmsg 1 3
inject_alert 4
injectmsg 5 1
for id in 6 7 8 9; do
	inject_alert "$id"
done

printf 'release\n' >&"$release_fd"
shutdown_when_empty
wait_shutdown
exec {release_fd}>&-

printf '00000000\n00000004\n00000005\n00000006\n00000007\n00000008\n00000009\n' > "$RSYSLOG_DYNNAME.expected"
cmp_exact_file "$RSYSLOG_DYNNAME.expected" "$RSYSLOG_OUT_LOG"
rm -rf "${RSYSLOG_DYNNAME}.spool"
exit_test
