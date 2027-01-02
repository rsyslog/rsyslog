#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Intent: with global(config.reloadOnHUP="on") every queue consumer enters
# ruleset processing through the config gate. The imdiag command
# reloadGateTest stops all gated workers at a batch boundary, replaces every
# ruleset body with "stop", restores the bodies and lets the workers go on.
#
# Setup: imtcp feeds ruleset "rs" (own LinkedList queue, 4 workers, batches
# of 2), which calls "sub" with a Direct queue, so the gate is also entered
# nested on the same thread. The main queue (default ruleset) has 4 workers.
#
# Stimulus: tcpflood sends messages while imdiag runs 300 gate iterations.
#
# Oracle:
#  - reloadGateTest reports applied=300 and timedout=0 (all workers reached a
#    batch boundary within the 2 s quiesce timeout each time);
#  - seq_check: no message is missing. A worker that ran ruleset code while
#    it should have been stopped would have executed the "stop" body and
#    discarded its messages.
#  - the startup warning about the experimental setting is in the log. This is
#    checked after shutdown, because rsyslogd writes its own messages while it
#    is already running, so the file can still be missing right after startup.
# The TSan lane also checks that the body swap is ordered by the gate.
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=40000
export QUEUE_EMPTY_CHECK_FUNC=wait_file_lines
generate_conf
add_conf '
global(config.reloadOnHUP="on")
main_queue(queue.workerThreads="4" queue.dequeueBatchSize="4")
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" address="127.0.0.1" port="0"
      listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port" ruleset="rs")

template(name="outfmt" type="string" string="%msg:F,58:2%\n")
ruleset(name="sub" queue.type="Direct") {
	:msg, contains, "msgnum:" action(type="omfile" template="outfmt"
					 file="'$RSYSLOG_OUT_LOG'")
}
ruleset(name="rs" queue.type="LinkedList" queue.workerThreads="4"
	queue.dequeueBatchSize="2") {
	call sub
}
'
startup
start_tcpflood_async flood_pid flood_marker -m $NUMMESSAGES
result=$(echo "reloadGateTest 300 2000" | $TESTTOOL_DIR/diagtalker -p$IMDIAG_PORT) || error_exit $?
echo "imdiag: $result"
wait_tcpflood_async $flood_pid $flood_marker
case "$result" in
*"iterations=300 applied=300 timedout=0 "*"result=0"*) ;;
*)	echo "FAIL: unexpected reloadGateTest result: $result"
	error_exit 1 ;;
esac
shutdown_when_empty
wait_shutdown
content_check 'config.reloadOnHUP="on" is experimental' "$RSYSLOG_DYNNAME.started"
seq_check
exit_test
