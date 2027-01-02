#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
# An output that is an array element is refused at configuration with
# overwriteOnConflict, the input itself or not: the result would be written
# to a member named "l[0]". A member of an array element is still accepted.
# Without the option, the existing element is reported for each message.
. "${srcdir:=.}/diag.sh" init
generate_conf
add_conf '
module(load="../plugins/mmjsontransform/.libs/mmjsontransform")

template(name="outfmt" type="string" string="%$!%|%$.ok%\n")

if $msg contains "msgnum:" then {
	set $.ret = parse_json("{ \"l\": [ { \"a.b\": 1 }, { \"in\": { \"c.d\": 2 } } ] }", "\$!");
	action(type="mmjsontransform" input="$!l[0]" output="$!l[0]" overwriteOnConflict="on")
	action(type="mmjsontransform" input="$!l[1]!in" output="$!l[1]" overwriteOnConflict="on")
	action(type="mmjsontransform" input="$!l[1]!in" output="$!l[1]!in" overwriteOnConflict="on")
	set $.ok = $parsesuccess;
	action(type="mmjsontransform" input="$!l[0]" output="$!l[0]")
	set $.ok = $.ok & "," & $parsesuccess;
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'

startup
injectmsg 0 1
shutdown_when_empty
wait_shutdown

export EXPECTED='{ "l": [ { "a.b": 1 }, { "in": { "c": { "d": 2 } } } ] }|OK,FAIL'
cmp_exact
content_check "mmjsontransform: output '\$!l[0]' is an array element, which is not supported with" "$RSYSLOG_DYNNAME.started"
content_check "mmjsontransform: output '\$!l[1]' is an array element, which is not supported with" "$RSYSLOG_DYNNAME.started"
content_check "mmjsontransform: output '\$!l[0]' already exists" "$RSYSLOG_DYNNAME.started"
exit_test
