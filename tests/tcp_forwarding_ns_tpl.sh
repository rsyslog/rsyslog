#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# Intent: an omfwd TCP action with networknamespace= and an action-level
# template must send every message into the given network namespace, and
# the template must be applied to what is sent.
# Setup: a private namespace (unique per run) with only loopback up; the
# minitcpsrv helper listens on 127.0.0.1 inside it. That address is not
# the host's listener, so data can only arrive if omfwd really switched
# into the namespace.
# Oracle: the template reduces each message to its number field; the
# helper writes what it receives to the output file, and seq_check must
# find exactly 0..9999. The helper signals readiness through a file after
# listen() succeeds, so rsyslogd never connects before it is up.
# Needs root and working "ip netns"; skipped otherwise.
. ${srcdir:=.}/diag.sh init
if [ "$(id -u)" != "0" ]; then
	echo "test needs root for network namespaces - skipping"
	exit 77
fi
require_netns_capable

NETNS="rstb_fwd_$$"
trap 'ip netns delete "$NETNS" > /dev/null 2>&1' EXIT
ip netns add "$NETNS"
ip netns exec "$NETNS" ip link set dev lo up

generate_conf
add_conf '
$MainMsgQueueTimeoutShutdown 10000
template(name="numonly" type="string" string="%msg:F,58:2%\n")
if $msg contains "msgnum:" then
	action(type="omfwd" protocol="tcp" target="127.0.0.1" port="'$TCPFLOOD_PORT'"
	       networknamespace="'$NETNS'" template="numonly")
'

READY_FILE="$RSYSLOG_DYNNAME.minitcpsrv.ready"
rm -f "$READY_FILE"
# minitcpsrv exits by itself once rsyslogd closes the connection
ip netns exec "$NETNS" ./minitcpsrv -t127.0.0.1 -p"$TCPFLOOD_PORT" \
	-f "$RSYSLOG_OUT_LOG" -L "$READY_FILE" &
# register it so the testbench stops it if the test aborts early
MINITCPSRVR_PIDS="${MINITCPSRVR_PIDS:-} $!"
wait_file_exists "$READY_FILE"

startup
injectmsg 0 10000
shutdown_when_empty
wait_shutdown
seq_check 0 9999
exit_test
