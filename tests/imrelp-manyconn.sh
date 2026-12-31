#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# adddd 2016-06-08 by RGerhards, released under ASL 2.0
# Open many simultaneous RELP sessions and verify all 100000 messages arrive
# in sequence. librelp 1.15+ limits sessions to 500 by default, so request 450
# connections there, leaving headroom for other sessions. Older versions retain
# the original 2000-connection stress. tcpflood may lower either request to fit
# the OS file descriptor limit; full ordered delivery remains the oracle.
. ${srcdir:=.}/diag.sh init
skip_platform "FreeBSD"  "This test currently does not work on FreeBSD"
export NUMMESSAGES=100000
export QUEUE_EMPTY_CHECK_FUNC=wait_file_lines
num_connections=2000
if ./check_relpEngineVersion 1.15.0 >/dev/null; then
	num_connections=450
fi
generate_conf
hold_listener_port TCPFLOOD_PORT
add_conf '
module(load="../plugins/imrelp/.libs/imrelp")
input(type="imrelp" port="'$TCPFLOOD_PORT'")

template(name="outfmt" type="string" string="%msg:F,58:2%\n")
:msg, contains, "msgnum:" action(type="omfile" template="outfmt"
			         file="'$RSYSLOG_OUT_LOG'")
'
startup
tcpflood -Trelp-plain -c-"$num_connections" -p$TCPFLOOD_PORT -m$NUMMESSAGES
shutdown_when_empty
wait_shutdown
seq_check
exit_test
