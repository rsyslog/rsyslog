#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
# The missing parents of the output are created, as "set" does, instead
# of failing the action.
. ${srcdir:=.}/diag.sh init

generate_conf
add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
module(load="../plugins/mmjsontransform/.libs/mmjsontransform")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")

template(name="outfmt" type="string" string="%$!%\n%$.%\n")

local4.* {
        set $!in!a.b = 1;
        set $.c = 2;
        action(type="mmjsontransform" input="$!in" output="$!x!y")
        action(type="mmjsontransform" input="$!in" output="$.d!e")
        action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'

startup
tcpflood -m1
shutdown_when_empty
wait_shutdown

export EXPECTED='{ "in": { "a.b": 1 }, "x": { "y": { "a": { "b": 1 } } } }
{ "c": 2, "d": { "e": { "a": { "b": 1 } } } }'
cmp_exact
exit_test
