#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
#
# An input whose parent is missing is absent: nothing is done, with or
# without a copy, and the action still transforms the next message.
. "${srcdir:=.}/diag.sh" init
generate_conf
add_conf '
module(load="../plugins/mmjsontransform/.libs/mmjsontransform")
main_queue(queue.workerThreads="1")
template(name="outfmt" type="string" string="%$!%\n")

if $msg contains "msgnum:" then {
	set $!m = "x";
	if $msg contains "msgnum:00000001:" then {
		set $!x!y!a.b = 1;
		set $!v!w!c.d = 2;
	}
	action(type="mmjsontransform" input="$!x!y" output="$!out")
	action(type="mmjsontransform" input="$!v!w" output="$!v!w" overwriteOnConflict="on")
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
startup
injectmsg 0 2
shutdown_when_empty
wait_shutdown

export EXPECTED='{ "m": "x" }
{ "m": "x", "x": { "y": { "a.b": 1 } }, "v": { "w": { "c": { "d": 2 } } }, "out": { "a": { "b": 1 } } }'
cmp_exact
exit_test
