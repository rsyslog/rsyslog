#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# test imuxsock with ruleset definition
# rgerhards, 2016-02-02 released under ASL 2.0
. ${srcdir:=.}/diag.sh init
check_logger_has_option_d
generate_conf
add_conf '
module(load="../plugins/imuxsock/.libs/imuxsock" sysSock.use="off")
input(	type="imuxsock" socket="'$RSYSLOG_DYNNAME'-testbench_socket"
	useSpecialParser="off"
	ruleset="testruleset"
	parseHostname="on")
template(name="outfmt" type="string" string="%msg:%\n")

ruleset(name="testruleset") {
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
startup
# send a message with trailing LF
logger -d -u $RSYSLOG_DYNNAME-testbench_socket test
# shutdown_when_empty only proves empty queues, not that the input has
# read what was just sent. Wait for the expected output; the short sleep
# stays so that unexpected extra messages can still show up.
wait_file_lines $RSYSLOG_OUT_LOG 1
./msleep 100
shutdown_when_empty
wait_shutdown
export EXPECTED=" test"
cmp_exact
exit_test
