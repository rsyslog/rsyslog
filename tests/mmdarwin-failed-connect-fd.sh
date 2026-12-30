#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Regression test: a failed connect() to the Darwin socket must not leak the
# socket descriptor. openSocket() used to reset the descriptor to INVLD_SOCK
# before its cleanup ran, so every failed connection attempt (first try in
# doAction plus every tryResume) left one AF_UNIX socket open.
#
# Stimulus: six messages hit an mmdarwin action whose socket path does not
# exist, spaced further apart than action.resumeInterval="1", so each one makes
# a new connection attempt (each logs "error connecting to Darwin", which also
# lands in the omfile output).
# Oracle: socket descriptors of rsyslogd (/proc/<pid>/fd -> socket:*) before and
# after the messages were processed. With the leak the count grows by one per
# failed attempt; without it the count stays the same. One extra socket is tolerated for
# an imdiag connection that may still be closing. Linux only (/proc). The
# 1.5 s spacing only ensures several attempts; the oracle compares the socket
# count with the attempts actually logged, so a slow host cannot fake a pass
# (the test fails if fewer than two attempts were logged).
. ${srcdir:=.}/diag.sh init
if [ ! -d /proc/self/fd ]; then
	echo "this test needs /proc/<pid>/fd"
	exit 77
fi
generate_conf
add_conf '
module(load="../contrib/mmdarwin/.libs/mmdarwin")
# only the injected message may reach mmdarwin, so all attempts happen
# between the two socket counts
if $msg contains "msgnum:" then {
	set $!x = "value";
	action(type="mmdarwin" socketpath="'$RSYSLOG_DYNNAME'.does-not-exist" key="certitude"
		fields="!x" action.resumeInterval="1")
}
action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
startup
pid=$(cat "$RSYSLOG_PIDBASE.pid")
count_sockets() {
	find "/proc/$pid/fd" -lname 'socket:*' 2>/dev/null | wc -l
}
wait_queueempty
before=$(count_sockets)
# Each message whose action finds the socket closed triggers one connection
# attempt. After a failure the action is suspended for resumeInterval (1 s),
# so the messages are spaced 1.5 s apart to make every one of them try again.
for i in 0 1 2 3 4 5; do
	injectmsg $i 1
	wait_content "msgnum:0000000$i"
	$TESTTOOL_DIR/msleep 1500
done
wait_queueempty
after=$(count_sockets)
attempts=$(grep -c "error connecting to Darwin" "$RSYSLOG_OUT_LOG")
echo "sockets before=$before after=$after, failed connection attempts=$attempts"
shutdown_when_empty
wait_shutdown
if [ "$attempts" -lt 2 ]; then
	echo "FAIL: expected several failed connection attempts, got $attempts"
	error_exit 1
fi
if [ "$after" -gt "$((before + 1))" ]; then
	echo "FAIL: socket descriptors leaked: before=$before after=$after"
	error_exit 1
fi
exit_test
