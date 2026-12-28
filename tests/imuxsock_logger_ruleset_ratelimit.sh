#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# rgerhards, 2016-02-18 released under ASL 2.0
echo \[imuxsock_logger_ruleset_ratelimit.sh\]: test imuxsock with ruleset definition
. ${srcdir:=.}/diag.sh init
check_logger_has_option_d
# shutdown_when_empty must not stop rsyslogd before imuxsock has read the
# datagram, so let it wait for the output line instead of the queues only.
export NUMMESSAGES=1
export QUEUE_EMPTY_CHECK_FUNC=wait_file_lines
generate_conf
add_conf '
module(load="../plugins/imuxsock/.libs/imuxsock" sysSock.use="off")
input(	type="imuxsock" socket="'$RSYSLOG_DYNNAME'-testbench_socket"
	useSpecialParser="off"
	ruleset="testruleset"
	rateLimit.Interval="2"
	parseHostname="on")
template(name="outfmt" type="string" string="%msg:%\n")

ruleset(name="testruleset") {
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
startup
# send a message with trailing LF
logger -d -u $RSYSLOG_DYNNAME-testbench_socket test
shutdown_when_empty # shut down rsyslogd when done processing messages
wait_shutdown	# we need to wait until rsyslogd is finished!
# The reference file resultdata/imuxsock_logger.log no longer exists, so
# the expected content is given here, as in imuxsock_logger.sh.
export EXPECTED=" test"
cmp_exact
exit_test
