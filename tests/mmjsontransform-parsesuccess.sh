#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
#
# Each action sets $parsesuccess, whatever the previous value: OK when
# the output was written, FAIL otherwise, a missing input included.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
module(load="../plugins/mmjsontransform/.libs/mmjsontransform")
main_queue(queue.workerThreads="1")
template(name="outfmt" type="string" string="%$.r1% %$.r2%\n")

if $msg contains "msgnum:" then {
	if $msg contains "msgnum:00000000:" then {
		set $.ret = parse_json("{ \"c.d\": 2 }", "\$!in");
		set $!out2 = 1;
	} else if $msg contains "msgnum:00000001:" then {
		set $.ret = parse_json("{ \"c.d\": 2 }", "\$!in");
		set $!out = 1;
	} else if $msg contains "msgnum:00000003:" then
		set $!in = "s";
	else if $msg contains "msgnum:00000004:" then
		set $.ret = parse_json("{ \"a..b\": 1 }", "\$!in");
	action(type="mmjsontransform" input="$!in" output="$!out")
	set $.r1 = $parsesuccess;
	action(type="mmjsontransform" input="$!in" output="$!out2")
	set $.r2 = $parsesuccess;
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
startup
injectmsg 0 5
shutdown_when_empty
wait_shutdown

export EXPECTED='OK FAIL
FAIL OK
FAIL FAIL
FAIL FAIL
FAIL FAIL'
cmp_exact
exit_test
