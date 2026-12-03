#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
#
# An invalid input leaves the message as it is: a key with an empty
# segment, an input that is not an object, an output that already exists,
# an output whose parent is not an object. The action is not left in the
# datafail state and transforms the next messages. Each failure is logged.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
module(load="../plugins/mmjsontransform/.libs/mmjsontransform")
main_queue(queue.workerThreads="1")
template(name="outfmt" type="string" string="%$!%\n")

if $msg contains "msgnum:" then {
	if $msg contains "msgnum:00000000:" then
		set $.ret = parse_json("{ \"a..b\": 1 }", "\$!in");
	else if $msg contains "msgnum:00000002:" then
		set $!in = "s";
	else if $msg contains "msgnum:00000004:" then {
		set $.ret = parse_json("{ \"e.f\": 3 }", "\$!in");
		set $!out = 1;
	} else if $msg contains "msgnum:00000006:" then {
		set $.ret = parse_json("{ \"g.h\": 4 }", "\$!in");
		set $!p = 1;
	} else
		set $.ret = parse_json("{ \"c.d\": 2 }", "\$!in");
	action(type="mmjsontransform" input="$!in" output="$!out")
	if $!p == 1 then
		action(type="mmjsontransform" input="$!in" output="$!p!out")
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
startup
injectmsg 0 8
shutdown_when_empty
wait_shutdown

export EXPECTED='{ "in": { "a..b": 1 } }
{ "in": { "c.d": 2 }, "out": { "c": { "d": 2 } } }
{ "in": "s" }
{ "in": { "c.d": 2 }, "out": { "c": { "d": 2 } } }
{ "in": { "e.f": 3 }, "out": 1 }
{ "in": { "c.d": 2 }, "out": { "c": { "d": 2 } } }
{ "in": { "g.h": 4 }, "p": 1, "out": { "g": { "h": 4 } } }
{ "in": { "c.d": 2 }, "out": { "c": { "d": 2 } } }'
cmp_exact
content_check "contains an empty segment" "$RSYSLOG_DYNNAME.started"
content_check "does not reference a JSON object" "$RSYSLOG_DYNNAME.started"
content_check "already exists" "$RSYSLOG_DYNNAME.started"
content_check "cannot be stored, a parent is not an object" "$RSYSLOG_DYNNAME.started"
check_not_present "unexpected error" "$RSYSLOG_DYNNAME.started"
exit_test
