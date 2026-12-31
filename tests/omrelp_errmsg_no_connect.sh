#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# add 2018-11-14 by Rainer Gerhards, released under ASL 2.0
#
# Checks that omrelp reports a target it cannot connect to. The omrelp
# target is RESERVED_CLOSED_TCP_PORT: reserve_closed_tcp_port keeps that
# port bound without listening, so connects are refused and no other
# process can start listening on it while the test runs.
# Oracle: after synchronized shutdown the omfile output contains omrelp's
# "could not connect to remote server" message. No timing is involved.
. ${srcdir:=.}/diag.sh init
# hold a port that refuses connections for the whole test
reserve_closed_tcp_port
generate_conf
add_conf '
module(load="../plugins/omrelp/.libs/omrelp")
action(type="omrelp" target="127.0.0.1" port="'$RESERVED_CLOSED_TCP_PORT'")
action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
startup
shutdown_when_empty
wait_shutdown

release_closed_tcp_port
content_check "could not connect to remote server"
exit_test
