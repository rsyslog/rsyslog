#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Intent: with global(config.reloadOnHUP="on") a reload that adds actions
# reserves new action numbers while the config gate is held and bumps the
# epoch; every worker must then grow its action table before it processes
# its next batch (M3b). imdiag "reloadGateGrowTest" does the reserve and
# bump, "reloadGateStatus" reads the registered workers' table sizes while
# the gate is held. The grow step also injects 3 simulated out-of-memory
# failures: the worker must then leave the gate, wait and retry instead of
# running a batch with a table that lacks the new numbers.
#
# Setup: one main queue worker, so exactly one gated worker exists and it is
# guaranteed to process the messages sent after the grow step.
#
# Oracle:
#  - before: capacity equals the table size of the worker (config actions);
#  - reloadGateGrowTest 1000 3 reports first=<old capacity> and the new
#    capacity old+1000;
#  - the out-of-memory error was logged (once) and processing went on;
#  - after more traffic, the worker's table (minTable=maxTable) equals the
#    new capacity, and seq_check finds every message.
# RR_FRONTEND=yaml (reload-gate-grow-yaml.sh) puts the same settings, input,
# template and ruleset into an included YAML file instead of RainerScript.
. ${srcdir:=.}/diag.sh init
RR_FRONTEND=${RR_FRONTEND:-rs}
[ "$RR_FRONTEND" = yaml ] && require_yaml_support
export NUMMESSAGES=20000
export QUEUE_EMPTY_CHECK_FUNC=wait_file_lines
generate_conf
if [ "$RR_FRONTEND" = yaml ]; then
	cat > "${RSYSLOG_DYNNAME}.grow.yaml" <<YAML
global:
  config.reloadOnHUP: "on"
mainqueue:
  queue.workerThreads: 1
modules:
  - load: "../plugins/imtcp/.libs/imtcp"
inputs:
  - type: imtcp
    address: "127.0.0.1"
    port: "0"
    listenPortFileName: "${RSYSLOG_DYNNAME}.tcpflood_port"
    ruleset: grow
templates:
  - name: outfmt
    type: string
    string: "%msg:F,58:2%\\n"
rulesets:
  - name: grow
    script: |
      :msg, contains, "msgnum:" action(type="omfile" template="outfmt" file="${RSYSLOG_OUT_LOG}")
YAML
	add_conf 'include(file="'${RSYSLOG_DYNNAME}'.grow.yaml")
'
else
	add_conf '
global(config.reloadOnHUP="on")
main_queue(queue.workerThreads="1")
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" address="127.0.0.1" port="0"
      listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
:msg, contains, "msgnum:" action(type="omfile" template="outfmt"
				 file="'$RSYSLOG_OUT_LOG'")
'
fi
startup
# startup only finds the port file name in the RainerScript config itself
[ "$RR_FRONTEND" = yaml ] && assign_tcpflood_port "$RSYSLOG_DYNNAME.tcpflood_port"
tcpflood -m 10000
wait_file_lines "$RSYSLOG_OUT_LOG" 10000
before=$(echo "reloadGateStatus" | $TESTTOOL_DIR/diagtalker -p$IMDIAG_PORT) || error_exit $?
echo "imdiag: $before"
cap0=$(echo "$before" | sed -n 's/.* capacity=\([0-9]*\).*/\1/p')
case "$before" in
*"slots=1 minTable=$cap0 maxTable=$cap0 capacity=$cap0 "*) ;;
*)	echo "FAIL: unexpected status before grow: $before"
	error_exit 1 ;;
esac
grow=$(echo "reloadGateGrowTest 1000 3" | $TESTTOOL_DIR/diagtalker -p$IMDIAG_PORT) || error_exit $?
echo "imdiag: $grow"
cap1=$((cap0 + 1000))
case "$grow" in
*"count=1000 fail=3 first=$cap0 capacity=$cap1 "*"result=0"*) ;;
*)	echo "FAIL: unexpected reloadGateGrowTest result: $grow"
	error_exit 1 ;;
esac
tcpflood -m 10000 -i 10000
wait_file_lines "$RSYSLOG_OUT_LOG" 20000
after=$(echo "reloadGateStatus" | $TESTTOOL_DIR/diagtalker -p$IMDIAG_PORT) || error_exit $?
echo "imdiag: $after"
case "$after" in
*"slots=1 minTable=$cap1 maxTable=$cap1 capacity=$cap1 "*) ;;
*)	echo "FAIL: worker table did not grow: $after"
	error_exit 1 ;;
esac
shutdown_when_empty
wait_shutdown
content_count_check "out of memory while growing a worker action table" 1 "$RSYSLOG_DYNNAME.started"
seq_check
exit_test
