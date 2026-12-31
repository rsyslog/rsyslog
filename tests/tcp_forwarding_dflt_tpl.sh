#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Verify TCP forwarding uses the module-level default omfwd template. The
# oracle is the complete 0..9999 sequence rendered by that template.
# Use the port published after listen() and check the file after receiver EOF.
# Added 2015-05-30 by rgerhards. Released under ASL 2.0.

. ${srcdir:=.}/diag.sh init
generate_conf
start_minitcpsrvr "$RSYSLOG_OUT_LOG" 1
add_conf '
$MainMsgQueueTimeoutShutdown 10000

template(name="outfmt" type="string" string="%msg:F,58:2%\n")

#this is what we want to test: setting the default template
module(load="builtin:omfwd" template="outfmt")

if $msg contains "msgnum:" then
	action(type="omfwd" target="127.0.0.1" port="'"$MINITCPSRVR_PORT1"'" protocol="tcp")
'

# now do the usual run
startup
# 10000 messages should be enough
injectmsg 0 10000
shutdown_when_empty # shut down rsyslogd when done processing messages
wait_shutdown
wait_minitcpsrvrs

seq_check 0 9999
exit_test
