#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
# Validate mmjsontransform writes to the local variable tree named by the
# output prefix, not to the message tree.
. ${srcdir:=.}/diag.sh init

generate_conf
add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
module(load="../plugins/mmjsontransform/.libs/mmjsontransform")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")

template(name="outfmt" type="string" string="%$.doc%|%$!%\n")

local4.* {
        set $.ret = parse_json("{ \"a.b\": \"value\", \"a.c\": 1 }", "\$!");
        action(type="mmjsontransform" input="$!" output="$.doc")
        action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'

startup
tcpflood -m1
shutdown_when_empty
wait_shutdown

export EXPECTED='{ "a": { "b": "value", "c": 1 } }|{ "a.b": "value", "a.c": 1 }'
cmp_exact
exit_test
