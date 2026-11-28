#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Verifies that imudp can listen on an address that does not exist on the
# host when ipfreebind is enabled (Linux IP_FREEBIND), and that the mode
# with logging reports it. 192.0.2.1 is in TEST-NET-1 (RFC 5737) and is
# never assigned to a local interface, so a plain bind() fails with
# EADDRNOTAVAIL and only the IP_FREEBIND retry can succeed.
# Oracle: the warning "bound address 192.0.2.1 IP free" must appear in the
# output file. The message is written while the listener is created during
# startup, so it is present once startup() has returned; no wait is needed.
# Skipped where IP_FREEBIND does not exist (non-Linux systems).
# added 2026-11-28 by Rainer Gerhards with the help of AI-Agents: Claude
# This file is part of the rsyslog project, released under ASL 2.0
. ${srcdir:=.}/diag.sh init
if [ "$(uname)" != "Linux" ]; then
	echo "IP_FREEBIND is Linux-specific - skipping test"
	exit 77
fi
export NUMMESSAGES=1
generate_conf
add_conf '
module(load="../plugins/imudp/.libs/imudp")
input(type="imudp" address="192.0.2.1" port="'$TCPFLOOD_PORT'" ipfreebind="2")
action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
startup
shutdown_immediate
wait_shutdown
content_check "bound address 192.0.2.1 IP free"
exit_test
