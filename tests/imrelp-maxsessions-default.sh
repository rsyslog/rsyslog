#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Robson Pereira.
#
# Verify that librelp's default limit of 500 sessions stays in effect when
# maxSessions is not configured. The oracle is the peer's view: 500 sessions
# complete the RELP open, the next connection is closed by the server, and a
# new session is accepted once one of the 500 is gone.
. ${srcdir:=.}/diag.sh init
require_plugin imrelp
if ! ./have_relpEngineSetMaxSessions; then
	echo "SKIP: this librelp version has no session limit"
	skip_test
fi
generate_conf
add_conf '
module(load="../plugins/imrelp/.libs/imrelp")
input(type="imrelp" address="127.0.0.1" port="0")
'
startup
assign_single_tcp_listener_port TCPFLOOD_PORT
if ! $PYTHON ${srcdir}/imrelp-maxsessions.py "$TCPFLOOD_PORT" 500; then
	error_exit 1
fi
shutdown_when_empty
wait_shutdown
exit_test
