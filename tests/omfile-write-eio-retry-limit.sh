#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
#
# omfile reopens its file and retries the write when write() fails with EIO
# or ENOTCONN, because a new descriptor may work on a network file system.
# This must stay bounded: a persistent error must not make rsyslog retry the
# same write forever at full speed. After 3 reopens without progress the
# stream gives up and omfile suspends the action, so the action's normal
# retry and backoff (action.resumeInterval/resumeRetryCount) takes over.
#
# An LD_PRELOAD shim (override_write_eio.c) makes write() to the second
# output file fail with EIO, either a given number of times or always.
#
# Part 1, transient error: the first 2 writes fail. The reopen retries
# inside the stream must get every message written (seq_check).
#
# Part 2, persistent error: every write fails. Before the fix the action
# retried one message forever, so the shutdown never completed and the test
# timed out. Now the stream gives up after 3 reopens and the action is
# suspended. The oracle is that the shutdown completes and that the
# "giving up" message is logged.
#
# Part 3, error outlasting the reopen budget: the first 5 writes fail, more
# than the 3 reopens allow. With action.resumeRetryCount="-1" the suspended
# action must retry later and still write every message (seq_check), so the
# budget does not turn a recoverable error into lost messages.
# action.resumeInterval="1" keeps the retry delay short.
. ${srcdir:=.}/diag.sh init
platform="$(uname)"
if [ "$platform" != "Linux" ]; then
	echo "platform is \"$platform\" - test requires /proc/self/fd and LD_PRELOAD support"
	skip_test
fi
skip_ASAN "LD_PRELOAD conflicts with ASan runtime load order"

# $1: extra action parameters for the action under test
write_conf() {
	generate_conf
	add_conf '
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
:msg, contains, "msgnum:" {
	action(type="omfile" template="outfmt" file=`echo $RSYSLOG2_OUT_LOG` '"$1"')
	stop
}
action(type="omfile" file=`echo $RSYSLOG_OUT_LOG`)
'
}

export RSYSLOG_PRELOAD=.libs/liboverride_write_eio.so
export RSYSLOG_TEST_WRITE_EIO_SUFFIX="/$RSYSLOG2_OUT_LOG"

# Part 1: transient error, recovered by reopening
write_conf ""
export RSYSLOG_TEST_WRITE_EIO_COUNT=2
startup
injectmsg 0 10
shutdown_when_empty
wait_shutdown
SEQ_CHECK_FILE="$RSYSLOG2_OUT_LOG" seq_check 0 9

# Part 2: persistent error, must not loop forever
write_conf ""
export RSYSLOG_TEST_WRITE_EIO_COUNT=-1
rm -f "$RSYSLOG_OUT_LOG" "$RSYSLOG2_OUT_LOG"
startup
injectmsg 0 1
shutdown_when_empty
wait_shutdown
content_check "write error persists after 3 reopen attempts" "$RSYSLOG_OUT_LOG"

# Part 3: error outlasts the reopen budget, the suspended action retries
write_conf 'action.resumeRetryCount="-1" action.resumeInterval="1"'
export RSYSLOG_TEST_WRITE_EIO_COUNT=5
rm -f "$RSYSLOG_OUT_LOG" "$RSYSLOG2_OUT_LOG"
startup
injectmsg 0 10
wait_file_lines "$RSYSLOG2_OUT_LOG" 10
shutdown_when_empty
wait_shutdown
SEQ_CHECK_FILE="$RSYSLOG2_OUT_LOG" seq_check 0 9
exit_test
