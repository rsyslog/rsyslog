#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Robson Pereira.
#
# Verify that the imrelp module parameter maxSessions limits the concurrent
# RELP sessions over all listeners. Two listeners share a limit of three. The
# oracle is the peer's view: three sessions complete the RELP open, one more
# connection to either listener is closed by the server, and a new session is
# accepted once one of the three is gone.
# The ports are selected before startup because the testbench can discover the
# port of a single port="0" listener only and librelp cannot report it.
. ${srcdir:=.}/diag.sh init
require_plugin imrelp
if ! ./have_relpEngineSetMaxSessions; then
	echo "SKIP: librelp has no relpEngineSetMaxSessions()"
	skip_test
fi
SECOND_PORT="$(get_free_port)"
generate_conf
add_conf '
module(load="../plugins/imrelp/.libs/imrelp" maxSessions="3")
input(type="imrelp" address="127.0.0.1" port="'$TCPFLOOD_PORT'")
input(type="imrelp" address="127.0.0.1" port="'$SECOND_PORT'")
'
startup
if ! $PYTHON ${srcdir}/imrelp-maxsessions.py "$TCPFLOOD_PORT,$SECOND_PORT" 3; then
	error_exit 1
fi
shutdown_when_empty
wait_shutdown
exit_test
