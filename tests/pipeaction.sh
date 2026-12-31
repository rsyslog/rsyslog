#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Test the pipe output action with a disk-backed main queue and a reader that
# stops for a while: with action.resumeRetryCount="-1", no message may be lost.
#
# Stimulus: ompipe does not block. When the pipe is full, it returns
# RS_RET_SUSPENDED and the core has to pass the same message again. The action
# has no queue of its own, so nothing else keeps this message. The messages
# need more room than the pipe has. The reader (pipe_slow_reader.py) reads
# nothing until the pipe has been full for half a second, then at most 64 KiB.
# It does this twice and then reads to the end. All messages need 180,000 bytes,
# so the rest always fills the pipe a second time.
#
# Oracle: the reader fails if the pipe was not full each time, so the action
# really had to be suspended. After this all messages must be in the output
# file, once each. Without the retry, one message is missing per suspension.
# Reading is outside of rsyslog's queue accounting. So we wait for the lines in
# the file, an empty main queue alone is not enough.
#
# segmented-diskqueue-pipeaction.sh runs the same test with a segmentedDisk
# main queue and a YAML configuration, this one uses legacy statements.
# added 2009-11-05 by RGerhards

# create the pipe and start a background process that reads data from
# it into the "regular" work file
. ${srcdir:=.}/diag.sh init
check_command_available python3
export NUMMESSAGES=20000 # 9 bytes each, the pipe has 64 KiB
# per-test FIFO name: pipeaction.sh and segmented-diskqueue-pipeaction.sh
# share this script and may run at the same time under make check -j
FIFO="$RSYSLOG_DYNNAME.fifo"
generate_conf
if [ "${QUEUE_TYPE:-disk}" = "segmentedDisk" ]; then
	add_conf '
global(workDirectory="'${RSYSLOG_DYNNAME}'.spool")
main_queue(queue.type="segmentedDisk" queue.filename="mainq")
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
if ($msg contains "msgnum:") then
	action(type="ompipe" pipe="'$FIFO'" template="outfmt"
	       action.resumeRetryCount="-1" action.resumeInterval="1")
'
else
	add_conf '
$MainMsgQueueTimeoutShutdown 10000

# set spool locations and switch queue to disk-only mode
$WorkDirectory '$RSYSLOG_DYNNAME'.spool
$MainMsgQueueFilename mainq
$MainMsgQueueType disk

$ActionResumeRetryCount -1
$ActionResumeInterval 1
$template outfmt,"%msg:F,58:2%\n"
# with pipes, we do not need to use absolute path names, so
# we can simply refer to our working pipe via the usual relative
# path name
:msg, contains, "msgnum:" |'$FIFO';outfmt
'
fi
rm -f "$FIFO"
mkfifo "$FIFO"
$PYTHON "$srcdir/pipe_slow_reader.py" "$FIFO" "$RSYSLOG_OUT_LOG" &
READER=$!

# now do the usual run
startup
injectmsg 0 $NUMMESSAGES
wait_file_lines "$RSYSLOG_OUT_LOG" "$NUMMESSAGES"
shutdown_when_empty
wait_shutdown

# the reader ends when rsyslogd has closed the pipe
wait $READER || error_exit 1 "the reader failed, see its message above"
rm -f "$FIFO"

# and continue the usual checks
seq_check
exit_test
