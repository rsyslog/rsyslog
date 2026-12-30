#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check that the script_error() state of one message does not carry over to
# the next message of the same batch.
# Two messages are sent on one connection: "app", for which parse_json()
# fails, then "sshd", for which no function is called before script_error()
# is read. The ruleset queue has a single worker and a minimum dequeue batch
# size of 2, so both messages are processed in one batch, in that order.
# The test passes if script_error() is 1 for "app" and 0 for "sshd"; it fails
# if "sshd" sees the stale 1. The 10 second batch timeout is only an upper
# bound for the case that the second message is slow to arrive; if it ever
# expired, the messages would be in separate batches and the test would still
# pass, so it cannot cause a false failure.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" address="127.0.0.1" port="0" ruleset="rs"
	listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")
template(name="outfmt" type="string" string="%programname% %$.err%\n")

ruleset(name="rs" queue.type="linkedList"
		queue.workerThreads="1"
		queue.dequeueBatchSize="2"
		queue.minDequeueBatchSize="2"
		queue.minDequeueBatchSize.timeout="10000") {
	if $programname == "app" then {
		set $.rc = parse_json($msg, "\$!app");
	}
	set $.err = script_error();
	action(type="omfile" file=`echo $RSYSLOG_OUT_LOG` template="outfmt")
}
'
startup
echo '<13>Oct 11 22:14:15 host2 app: {bad
<86>Oct 11 22:14:15 host1 sshd: login ok' > $RSYSLOG_DYNNAME.input
tcpflood -B -I $RSYSLOG_DYNNAME.input
shutdown_when_empty
wait_shutdown

export EXPECTED='app 1
sshd 0'
cmp_exact $RSYSLOG_OUT_LOG

exit_test
