#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Intent: without config.reloadOnHUP="on" (here: "report") the queues use the
# plain consumer and the config gate is not in use. reloadGateTest must
# refuse to run, because swapping a ruleset body would not be safe, and
# message processing must stay unaffected.
#
# Oracle: the imdiag answer starts with "ERROR:" and names the refusal code
# (-2467, RS_RET_CONF_RELOAD_UNSUPPORTED); all injected messages arrive.
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=1000
export QUEUE_EMPTY_CHECK_FUNC=wait_file_lines
generate_conf
add_conf '
global(config.reloadOnHUP="report")
main_queue(queue.workerThreads="2")
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
:msg, contains, "msgnum:" action(type="omfile" template="outfmt"
				 file="'$RSYSLOG_OUT_LOG'")
'
startup
injectmsg 0 $NUMMESSAGES
result=$(echo "reloadGateTest 5" | $TESTTOOL_DIR/diagtalker -p$IMDIAG_PORT) || error_exit $?
echo "imdiag: $result"
case "$result" in
*"ERROR: reloadGateTest:"*"applied=0"*"result=-2467"*) ;;
*)	echo "FAIL: reloadGateTest did not refuse without the gate: $result"
	error_exit 1 ;;
esac
shutdown_when_empty
wait_shutdown
seq_check
exit_test
