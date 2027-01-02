#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Intent: a gated worker that hands a message to a ruleset with a Direct
# queue runs that ruleset on its own thread, but through the thread's dummy
# wti_t, not its worker wti_t. That nested gate entry must not park while
# the outer entry is inside, otherwise every quiesce request would wait for
# a worker that itself waits for the gate, until the timeout.
#
# Setup: global(config.reloadOnHUP="on"); imtcp feeds the main queue (4
# workers, small batches), which forwards every message with omruleset to ruleset "direct"
# (queue.type="Direct"), which writes the file.
#
# Stimulus: tcpflood sends while imdiag runs 200 reloadGateTest iterations with a
# 2 s quiesce timeout each.
#
# Oracle: applied=200 and timedout=0 (the nested entries never blocked a
# quiesce), and seq_check finds every message (no worker ran ruleset code
# while the bodies were replaced by "stop").
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=20000
export QUEUE_EMPTY_CHECK_FUNC=wait_file_lines
generate_conf
add_conf '
global(config.reloadOnHUP="on")
main_queue(queue.workerThreads="4" queue.dequeueBatchSize="2")
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" address="127.0.0.1" port="0"
      listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")
module(load="../plugins/omruleset/.libs/omruleset")
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
ruleset(name="direct" queue.type="Direct") {
	:msg, contains, "msgnum:" action(type="omfile" template="outfmt"
					 file="'$RSYSLOG_OUT_LOG'")
}
$ActionOmrulesetRulesetName direct
:msg, contains, "msgnum:" :omruleset:
'
startup
start_tcpflood_async flood_pid flood_marker -m $NUMMESSAGES
result=$(echo "reloadGateTest 200 2000" | $TESTTOOL_DIR/diagtalker -p$IMDIAG_PORT) || error_exit $?
echo "imdiag: $result"
wait_tcpflood_async $flood_pid $flood_marker
case "$result" in
*"iterations=200 applied=200 timedout=0 "*"result=0"*) ;;
*)	echo "FAIL: unexpected reloadGateTest result: $result"
	error_exit 1 ;;
esac
shutdown_when_empty
wait_shutdown
seq_check
exit_test
