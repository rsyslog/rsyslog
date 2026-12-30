#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Checks that foreach does not stop rule processing when it removes its
# iterator variable after the loop: neither when the last array element is
# JSON null, nor when the loop body already unset the variable. Also checks
# that unset removes a variable that holds JSON null.
# Pass: each of the three records reaches the action behind the loop, with
# both iterations counted and neither $.tag nor $!nope left over.
# Fail: a record is missing behind the loop or one of the variables survived.
# This file is part of the rsyslog project, released under ASL 2.0
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
module(load="../plugins/mmjsonparse/.libs/mmjsonparse")
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")

template(name="outfmt" type="string" string="%$!% %$.%\n")

action(type="mmjsonparse")
foreach ($.tag in $!tags) do {
	set $.seen = $.seen & "+";
	if $!id == "unset-in-body" then
		unset $.tag;
}
unset $!nope;
unset $!tags;
action(type="omfile" file=`echo $RSYSLOG_OUT_LOG` template="outfmt")
'
startup
tcpflood -m 1 -M "\"<167>Mar  6 16:57:54 172.20.245.8 test: @cee: { \\\"id\\\": \\\"null-last\\\", \\\"tags\\\": [\\\"a\\\", null] }\""
tcpflood -m 1 -M "\"<167>Mar  6 16:57:54 172.20.245.8 test: @cee: { \\\"id\\\": \\\"unset-in-body\\\", \\\"tags\\\": [\\\"a\\\", \\\"b\\\"] }\""
tcpflood -m 1 -M "\"<167>Mar  6 16:57:54 172.20.245.8 test: @cee: { \\\"id\\\": \\\"unset-null\\\", \\\"tags\\\": [\\\"a\\\", \\\"b\\\"], \\\"nope\\\": null }\""
shutdown_when_empty
wait_shutdown
content_check '{ "id": "null-last" } { "seen": "++" }'
content_check '{ "id": "unset-in-body" } { "seen": "++" }'
content_check '{ "id": "unset-null" } { "seen": "++" }'
exit_test
