#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# adddd 2016-06-08 by RGerhards, released under ASL 2.0
# Open many simultaneous RELP sessions and verify all 100000 messages arrive
# in sequence. librelp 1.15+ limits sessions to 500 by default, so maxSessions
# is raised there, with headroom above the 2000 connections. Older versions have
# no limit. tcpflood may lower the number of connections to fit the OS file
# descriptor limit; full ordered delivery remains the oracle.
. ${srcdir:=.}/diag.sh init
skip_platform "FreeBSD"  "This test currently does not work on FreeBSD"
export NUMMESSAGES=100000
export QUEUE_EMPTY_CHECK_FUNC=wait_file_lines
num_connections=2000
max_sessions=
if ./have_relpEngineSetMaxSessions; then
	max_sessions='maxSessions="2100"'
fi
generate_conf
add_conf '
module(load="../plugins/imrelp/.libs/imrelp" '"$max_sessions"')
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
