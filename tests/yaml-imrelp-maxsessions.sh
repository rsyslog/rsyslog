#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Robson Pereira.
#
# Verify that maxSessions works as imrelp module parameter in YAML
# configurations. The oracle is the peer's view: two sessions complete the
# RELP open, the third connection is closed by the server, and a new session
# is accepted once one of the two is gone.
. ${srcdir:=.}/diag.sh init
require_plugin imrelp
require_yaml_support
if ! ./have_relpEngineSetMaxSessions; then
	echo "SKIP: librelp has no relpEngineSetMaxSessions()"
	skip_test
fi
generate_conf
cat >"${RSYSLOG_DYNNAME}.imrelp.yaml" <<YAML_EOF
modules:
  - load: "../plugins/imrelp/.libs/imrelp"
    maxSessions: 2
inputs:
  - type: imrelp
    address: "127.0.0.1"
    port: "0"
YAML_EOF
add_conf '
include(file="'"${RSYSLOG_DYNNAME}"'.imrelp.yaml")
'
startup
assign_single_tcp_listener_port TCPFLOOD_PORT
if ! $PYTHON ${srcdir}/imrelp-maxsessions.py "$TCPFLOOD_PORT" 2; then
	error_exit 1
fi
shutdown_when_empty
wait_shutdown
exit_test
