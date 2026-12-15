#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
#
# With reportFailures="off", a message that cannot be transformed logs
# no error, only $parsesuccess tells. By default the error is logged.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
module(load="../plugins/mmjsontransform/.libs/mmjsontransform")
main_queue(queue.workerThreads="1")
template(name="outfmt" type="string" string="%$.r% %$!%\n")

if $msg contains "msgnum:" then {
	if $msg contains "msgnum:00000000:" then
		set $.ret = parse_json("{ \"a..b\": 1 }", "\$!in");
	else if $msg contains "msgnum:00000001:" then
		set $!in = "s";
	else if $msg contains "msgnum:00000002:" then {
		set $.ret = parse_json("{ \"e.f\": 3 }", "\$!in");
		set $!out = 1;
	} else if $msg contains "msgnum:00000003:" then
		set $.ret = parse_json("{ \"c.d\": 2 }", "\$!in");
	else if $msg contains "msgnum:00000004:" then
		set $!on = "s";
	else {
		set $.ret = parse_json("{ \"g.h\": 4 }", "\$!in");
		set $!p = 1;
	}
	action(type="mmjsontransform" input="$!in" output="$!out" reportFailures="off")
	set $.r = $parsesuccess;
	if $!p == 1 then
		action(type="mmjsontransform" input="$!in" output="$!p!out" reportFailures="off")
	action(type="mmjsontransform" input="$!on" output="$!onout")
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
startup
injectmsg 0 6
shutdown_when_empty
wait_shutdown

export EXPECTED='FAIL { "in": { "a..b": 1 } }
FAIL { "in": "s" }
FAIL { "in": { "e.f": 3 }, "out": 1 }
OK { "in": { "c.d": 2 }, "out": { "c": { "d": 2 } } }
FAIL { "on": "s" }
OK { "in": { "g.h": 4 }, "p": 1, "out": { "g": { "h": 4 } } }'
cmp_exact
content_count_check "mmjsontransform:" 1 "$RSYSLOG_DYNNAME.started"
content_check "does not reference a JSON object" "$RSYSLOG_DYNNAME.started"
exit_test
