#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
# With overwriteOnConflict, the output replaces an existing property, the
# input itself included, and its parents that are not objects. The later
# value replaces an incompatible one in both modes. Objects are still
# merged. An empty segment leaves the message as it is and the action
# keeps transforming the next ones.
. "${srcdir:=.}/diag.sh" init

generate_conf
add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
module(load="../plugins/mmjsontransform/.libs/mmjsontransform")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")

template(name="outfmt" type="string" string="%$!%\n")

local4.* {
        if ($msg contains "msgnum:00000000:") then {
                set $.ret = parse_json("{ \"a\": 1, \"a.b\": 2 }", "\$!");
        } else if ($msg contains "msgnum:00000001:") then {
                set $.ret = parse_json("{ \"a.b\": 2, \"a\": 1 }", "\$!");
        } else if ($msg contains "msgnum:00000002:") then {
                set $.ret = parse_json("{ \"a.b\": 1, \"a.b.c\": 2 }", "\$!");
        } else if ($msg contains "msgnum:00000003:") then {
                set $.ret = parse_json("{ \"x\": { \"y\": 1 }, \"x.y\": 2 }", "\$!");
        } else if ($msg contains "msgnum:00000004:") then {
                set $.ret = parse_json("{ \"p\": { \"q\": { \"r\": 1, \"s\": 1 } }, \"p.q\": { \"r\": 2 } }", "\$!");
        } else if ($msg contains "msgnum:00000005:") then {
                set $.ret = parse_json("{ \"a\": { \"b\": 1 }, \"a.b\": 2 }", "\$!");
        } else if ($msg contains "msgnum:00000006:") then {
                set $.ret = parse_json("{ \"in\": { \"a.b\": 1, \"c\": 1 } }", "\$!");
        } else if ($msg contains "msgnum:00000008:") then {
                set $.ret = parse_json("{ \"in\": { \"a.b\": 1 }, \"v\": 1 }", "\$!");
        } else if ($msg contains "msgnum:00000009:") then {
                set $.ret = parse_json("{ \"c.d\": 3 }", "\$!");
        } else {
                set $.ret = parse_json("{ \"a..b\": 1 }", "\$!");
        }
        if ($msg contains "msgnum:00000005:") then {
                action(type="mmjsontransform" mode="flatten" input="$!" output="$!" overwriteOnConflict="on")
        } else if ($msg contains "msgnum:00000006:") then {
                action(type="mmjsontransform" input="$!in" output="$!in" overwriteOnConflict="on")
        } else if ($msg contains "msgnum:00000008:") then {
                action(type="mmjsontransform" input="$!in" output="$!v!y" overwriteOnConflict="on")
        } else {
                action(type="mmjsontransform" input="$!" output="$!" overwriteOnConflict="on")
        }
        action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'

startup
tcpflood -m10
shutdown_when_empty
wait_shutdown

export EXPECTED='{ "a": { "b": 2 } }
{ "a": 1 }
{ "a": { "b": { "c": 2 } } }
{ "x": { "y": 2 } }
{ "p": { "q": { "r": 2, "s": 1 } } }
{ "a.b": 2 }
{ "in": { "a": { "b": 1 }, "c": 1 } }
{ "a..b": 1 }
{ "in": { "a.b": 1 }, "v": { "y": { "a": { "b": 1 } } } }
{ "c": { "d": 3 } }'
cmp_exact
content_check "dotted path 'a..b' contains an empty segment" "$RSYSLOG_DYNNAME.started"
exit_test
