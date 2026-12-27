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
# find exactly 0..9999 after receiver EOF. The helper publishes its port
# after listen() succeeds, so rsyslogd never connects before it is up.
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
PORT_FILE="$RSYSLOG_DYNNAME.minitcpsrv.port"
# Bind and discover the port inside the same namespace as the target.
ip netns exec "$NETNS" ./minitcpsrv -t127.0.0.1 -p 0 \
	-f "$RSYSLOG_OUT_LOG" -P "$PORT_FILE" &
MINITCPSRVR_PIDS="${MINITCPSRVR_PIDS:-} $!"
assign_rs_port "$PORT_FILE"

add_conf '
$MainMsgQueueTimeoutShutdown 10000
template(name="numonly" type="string" string="%msg:F,58:2%\n")
if $msg contains "msgnum:" then
	action(type="omfwd" protocol="tcp" target="127.0.0.1" port="'"$RS_PORT"'"
	       networknamespace="'$NETNS'" template="numonly")
'

startup
injectmsg 0 10000
shutdown_when_empty
wait_shutdown
wait_minitcpsrvrs
seq_check 0 9999
exit_test
