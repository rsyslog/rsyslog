#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0

# Force a health-check failover by reserving a non-listening primary port.
# The exceptional first path must contain only message zero. All subsequent
# messages must appear exactly once at the normal path on the live server.
. ${srcdir:=.}/diag.sh init

export NUMMESSAGES=10000
export RSYSLOG_DEBUG="debug nologfuncflow noprintmutexaction nostdout"
export RSYSLOG_DEBUGLOG="$RSYSLOG_DYNNAME.receiver.debuglog"

omhttp_start_server 0 --offline-port-file "$RSYSLOG_DYNNAME.offline"
: "${omhttp_server_lstnport:?test server did not publish its port}"
offline_port=$(cat "$RSYSLOG_DYNNAME.offline")

generate_conf
add_conf '
template(name="tpl" type="string"
	 string="{\"msgnum\":\"%msg:F,58:2%\"}")
template(name="dynrestpath" type="string" string="%$.route%")

module(load="../contrib/omhttp/.libs/omhttp")

if $msg contains "msgnum:" then {
    set $.route = "my/endpoint";
    if $msg contains "msgnum:00000000" then set $.route = "my/first";
	action(
		# Payload
		name="my_http_action"
		type="omhttp"
		errorfile="'$RSYSLOG_DYNNAME/omhttp.error.log'"
		template="tpl"

		server=["127.0.0.1:'$offline_port'", "127.0.0.1:'$omhttp_server_lstnport'"]
		checkpath="ping"
		dynrestpath = "on"
		restpath="dynrestpath"

		batch="on"
		batch.format="jsonarray"
		batch.maxsize="1000"

		# Auth
		usehttps="off"
    )
}
'
startup
injectmsg
shutdown_when_empty
wait_shutdown
omhttp_get_data "$omhttp_server_lstnport" my/first jsonarray
cmp -s "$RSYSLOG_OUT_LOG" <(printf '00000000\n') || error_exit 1
omhttp_get_data "$omhttp_server_lstnport" my/endpoint jsonarray
omhttp_stop_server
seq_check 1 $((NUMMESSAGES - 1))
exit_test
