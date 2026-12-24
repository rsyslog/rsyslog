#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
#
# "reset" over a whole tree ($!, $., $/) replaces it, as it does for any
# other variable, while "set" still merges two objects. reset used to
# merge like set.
. ${srcdir:=.}/diag.sh init
require_plugin imdiag
generate_conf
add_conf '
template(name="outmsg" type="string" string="%$!all-json%\n")
template(name="outloc" type="string" string="%$.%\n")
template(name="outglb" type="string" string="%$/%\n")
if $msg contains "msgnum:" then {
	set $!a.b = "value";
	set $.obj!a!b = "value";
	reset $! = $.obj;
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outmsg")
	set $.add!y = 3;
	set $! = $.add;
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outmsg")
	set $/g = 1;
	reset $/ = $.add;
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outglb")
	reset $. = $.add;
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outloc")
}
'
startup
injectmsg 0 1
shutdown_when_empty
wait_shutdown

export EXPECTED='{ "a": { "b": "value" } }
{ "a": { "b": "value" }, "y": 3 }
{ "y": 3 }
{ "y": 3 }'
cmp_exact
exit_test
