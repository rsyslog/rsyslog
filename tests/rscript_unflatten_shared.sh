#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
#
# unflatten() takes a reference on the leaf values of its argument: leaves
# of every type, an argument shared with the selector cache (both else-if
# conditions read $!), and results assigned with set and reset.
. "${srcdir:=.}/diag.sh" init
generate_conf
add_conf '
module(load="../contrib/fmunflatten/.libs/fmunflatten")
template(name="outfmt" type="string" string="%$.u%\n%$!%\n")

if $msg contains "msgnum:" then {
	set $.ret = parse_json("{ \"a.s\": \"v\", \"a.n\": 1, \"a.d\": 1.5, \"a.t\": true, \"a.z\": null, \"l\": [ 1, { \"b.c\": 2 } ] }", "\$!");
	if get_property(unflatten($!, "."), "a") == "x" then {
		set $.u = "unexpected";
	} else if get_property(unflatten($!, "."), "a") != "x" then {
		set $.u = unflatten($!, ".");
	}
	reset $! = unflatten($!, ".");
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
startup
injectmsg 0 1
shutdown_when_empty
wait_shutdown

export EXPECTED='{ "a": { "s": "v", "n": 1, "d": 1.5, "t": true, "z": null }, "l": [ 1, { "b.c": 2 } ] }
{ "a": { "s": "v", "n": 1, "d": 1.5, "t": true, "z": null }, "l": [ 1, { "b.c": 2 } ] }'
cmp_exact
exit_test
