#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
# A whole $! or $. tree, and a subtree, transformed in place, rewritten
# without a copy.
# A tree that is not an object is left as it is and reported, with the
# error code of an invalid input (2309), not of a conflict.
. "${srcdir:=.}/diag.sh" init

generate_conf
add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
module(load="../plugins/mmjsontransform/.libs/mmjsontransform")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")

template(name="outfmt" type="string" string="%$!% %$.%\n")
template(name="outglb" type="string" string="%$/%\n")

local4.* {
        if ($msg contains "msgnum:00000000:") then {
                set $!a.b = 1;
                set $.c.d = 2;
                action(type="mmjsontransform" input="$!" output="$!" overwriteOnConflict="on")
                action(type="mmjsontransform" input="$." output="$." overwriteOnConflict="on")
        } else {
                reset $! = 1;
                set $.e = 3;
                set $.f!g.h = 4;
                set $/g!i.j = 5;
                action(type="mmjsontransform" input="$!" output="$!" overwriteOnConflict="on")
                action(type="mmjsontransform" input="$.f" output="$.f" overwriteOnConflict="on")
                action(type="mmjsontransform" input="$/g" output="$/g" overwriteOnConflict="on")
                action(type="omfile" file="'$RSYSLOG2_OUT_LOG'" template="outglb")
        }
        action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'

startup
tcpflood -m2
shutdown_when_empty
wait_shutdown

export EXPECTED='{ "a": { "b": 1 } } { "c": { "d": 2 } }
1 { "e": 3, "f": { "g": { "h": 4 } } }'
cmp_exact
content_check --regex "input '[\$]!' does not reference a JSON object .*/e/2309 " "$RSYSLOG_DYNNAME.started"
export EXPECTED='{ "g": { "i": { "j": 5 } } }'
cmp_exact "$RSYSLOG2_OUT_LOG"
exit_test
