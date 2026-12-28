#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# add 2020-05-14 by alorbach, released under ASL 2.0
#
# Checks imtcp octet-counted framing with messages as large as the configured
# maximum. tcpflood sends NUMMESSAGES octet-counted frames (-O), each with
# TEST_BYTES_SENDSIZE bytes of extra data, which makes a frame about as long
# as maxMessageSize (4k). discardTruncatedMsg is on.
# Oracle, checked after synchronized shutdown:
# - the output holds exactly NUMMESSAGES records from input "imtcp". With
#   octet counting every frame must become exactly one message; a frame that
#   is split, merged with its neighbour or lost changes this count.
# - the output is at least TEST_BYTES_EXPECTED bytes long. This is a coarse
#   lower bound (15980 bytes, a correct run writes about 41000): it only
#   shows that the payloads were not cut down to a fraction of their size.
# There is no timing in this test; the listener port is assigned by the
# kernel and read from listenPortFileName.
export NUMMESSAGES=10
export TEST_BYTES_SENDSIZE=4037
export TEST_BYTES_EXPECTED=$(((TEST_BYTES_SENDSIZE/2 - 420) * NUMMESSAGES)) # 15980
. ${srcdir:=.}/diag.sh init

generate_conf
add_conf '
global(
	workDirectory="'$RSYSLOG_DYNNAME.spool'"
	maxMessageSize="4k"
)
module(	load="../plugins/imtcp/.libs/imtcp"
	MaxSessions="10000"
	discardTruncatedMsg="on"
)
input(
	type="imtcp"
	name="imtcp"
	port="0"
	listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port"
	ruleset="print"
)

template(name="print_message" type="list"){
	constant(value="inputname: ")
	property(name="inputname")
	constant(value=", strlen: ")
	property(name="$!strlen")
	constant(value=", message: ")
	property(name="msg")
	constant(value="\n")
}
ruleset(name="print") {
	set $!strlen = strlen($msg);
	action(
		type="omfile" template="print_message"
		file=`echo $RSYSLOG_OUT_LOG`
	)
}
'
startup
tcpflood -m$NUMMESSAGES -d $TEST_BYTES_SENDSIZE -O

shutdown_when_empty # shut down rsyslogd when done processing messages
wait_shutdown

content_count_check --regex "inputname: imtcp, strlen:" ${NUMMESSAGES}

count=$(wc -c < $RSYSLOG_OUT_LOG)
if [ $count -lt $TEST_BYTES_EXPECTED ]; then
	echo
	echo "FAIL: expected bytes count $count did not match $TEST_BYTES_EXPECTED. "
	echo
	echo "First 100 bytes of $RSYSLOG_OUT_LOG are: "
	head -c 100 $RSYSLOG_OUT_LOG
	echo 
	echo "Last 100 bytes of $RSYSLOG_OUT_LOG are: "
	tail -c 100 $RSYSLOG_OUT_LOG
	error_exit 1
else
	echo "Found $count bytes (Expected $TEST_BYTES_EXPECTED) in $RSYSLOG_OUT_LOG"
fi

exit_test
