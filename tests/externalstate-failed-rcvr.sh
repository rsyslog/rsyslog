#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This tests the action suspension via a file and ensure that it does
# NOT override actual target suspension state.
# This file is part of the rsyslog project, released under ASL 2.0
# Written 2019-01-08 by Rainer Gerhards
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=2500
export QUEUE_EMPTY_CHECK_FUNC=wait_seq_check

# The primary action targets RESERVED_CLOSED_TCP_PORT: reserve_closed_tcp_port
# (below) keeps that port bound without listening, so its connects are
# refused and nothing else can listen there while the test runs.
# Oracle: the external state file says READY, but the target is really down,
# so all NUMMESSAGES messages must arrive via the failover action. The
# sequence check runs as queue-empty predicate (wait_seq_check).
# mimic some good state in external statefile:
printf "%s" "READY" > $RSYSLOG_DYNNAME.STATE

# hold a port that refuses connections for the whole test
reserve_closed_tcp_port
generate_conf
add_conf '
$template outfmt,"%msg:F,58:2%\n"

:msg, contains, "msgnum:" {
	action(name="primary" type="omfwd" target="127.0.0.1" port="'$RESERVED_CLOSED_TCP_PORT'"
		protocol="tcp" action.externalstate.file="'$RSYSLOG_DYNNAME'.STATE")
	action(name="failover" type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt"
		action.execOnlyWhenPreviousIsSuspended="on")
}
'
startup
injectmsg
shutdown_when_empty
wait_shutdown
# note: we do NOT need to do a check_seq as this was already done as part of the
# queue empty predicate check
release_closed_tcp_port
exit_test
