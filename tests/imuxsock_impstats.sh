#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check the impstats counters of imuxsock under rate limiting.
# An imuxsock input with RateLimit.Burst="750" and RateLimit.Interval="10"
# gets 1000 messages from one logger process over its datagram socket;
# they must arrive within one 10-second interval. impstats writes its
# counters to a file every second.
# Oracle: the statistics file has an imuxsock line with submitted=750,
# ratelimit.discarded=250 and ratelimit.numratelimiters=1.
# Synchronization: an empty queue does not show that imuxsock has read all
# datagrams or that impstats has reported them, so before shutdown the test
# waits until a statistics line with submitted=750 and
# ratelimit.discarded=250 exists (wait_content). If it never appears, the
# test fails after TB_TEST_TIMEOUT; that bound is hang protection only.
# added 2025-03-17 by Croppi. Released under ASL 2.0
. ${srcdir:=.}/diag.sh init
generate_conf
export STATSFILE="$RSYSLOG_DYNNAME.stats"
add_conf '
module(load="../plugins/impstats/.libs/impstats" log.file="'$STATSFILE'"
	interval="1" ruleset="stats" log.syslog="off")
template(name="outfmt" type="string" string="%msg:F,58:2%\n")

ruleset(name="stats") {
	stop # nothing to do here
}

module(load="../plugins/imuxsock/.libs/imuxsock" sysSock.use="off")
input(type="imuxsock" Socket="'$RSYSLOG_DYNNAME'-testbench_socket" RateLimit.Interval="10" RateLimit.Burst="750" 
)

if $msg contains "msgnum:" then {
	:msg, contains, "msgnum:" action(type="omfile" template="outfmt"
			         file="'$RSYSLOG_OUT_LOG'")
}
'
startup
# 1000 messages should be enough
seq 1 1000 | sed 's/^/Test message /' | logger -d -u $RSYSLOG_DYNNAME-testbench_socket

# wait until imuxsock has read all messages and impstats has reported it
wait_content "submitted=750 ratelimit.discarded=250" "$STATSFILE"
shutdown_when_empty
wait_shutdown

cat -n $STATSFILE

# We submitted 1000 messages within 10 seconds, so we should have 750 messages in the queue and 250 discarded
content_check --regex "imuxsock: origin=imuxsock submitted=750 ratelimit.discarded=250 ratelimit.numratelimiters=1" "$STATSFILE"

exit_test
