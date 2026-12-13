#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check that the payload of a torn record at the end of a recovery segment
# is not searched for queue records. rsyslogd is killed with a backlog in a
# segmentedDisk queue. The inspector then appends what an append interrupted
# by the kill leaves behind: a complete record header and the first part of
# its payload. That part contains a complete copy of the record of message
# 200, as the text of a queued message may do.
# Pass: after the restart every message is delivered exactly once
# (seq_check). A record taken from the torn payload shows up as a duplicate.
# This file is part of the rsyslog project, released under ASL 2.0.
. ${srcdir:=.}/diag.sh init
check_command_available python3
export NUMMESSAGES=400
SPOOL_DIR="$PWD/${RSYSLOG_DYNNAME}.spool"

write_conf() {
	generate_conf
	add_conf '
module(load="../plugins/omtesting/.libs/omtesting")
global(workDirectory="'"$SPOOL_DIR"'")
main_queue(
	queue.type="segmentedDisk"
	queue.filename="mainq"
	queue.dequeueBatchSize="32"
	queue.saveOnShutdown="on"
)

template(name="outfmt" type="string" string="%msg:F,58:2%\n")
'"$1"'
if ($msg contains "msgnum:") then
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
}

write_conf ':omtesting:sleep 10 0'
startup
injectmsg 0 "$NUMMESSAGES"
shutdown_immediate
. "$srcdir/diag.sh" kill-immediate
wait_shutdown

# The action may have written the in-flight record before the kill. Nothing
# was committed, so the restarted queue replays all records: count only those.
rm -f "$RSYSLOG_OUT_LOG"

python3 "$srcdir/segdisk-inspect.py" "$SPOOL_DIR/mainq.segq" --append-torn-record 200 \
	> "${RSYSLOG_DYNNAME}.segdisk-inspect.json" || error_exit 1 "cannot append a torn record"

write_conf '# no delay during recovery'
startup
shutdown_when_empty
wait_shutdown
seq_check
rm -rf "$SPOOL_DIR"
exit_test
