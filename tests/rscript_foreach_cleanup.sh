#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Both loops must finish before the output action, even when the last
# entry is null or the body removes the iterator. Exact JSON also
# verifies that unset removes a key whose value was null.
. "${srcdir:=.}/diag.sh" init
generate_conf
add_conf '
template(name="outfmt" type="string" string="%$!%\n")
if $msg contains "msgnum:" then {
    set $.rc = parse_json("[1, null]", "\$!items");
    set $.rc = parse_json("null", "\$!removed");
    unset $!removed;
    set $!n = 0;
    foreach ($.item in $!items) do {
        set $!n = $!n + 1;
    }
    foreach ($.item in $!items) do {
        unset $.item;
        set $!n = $!n + 1;
    }
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}'
startup
injectmsg 0 1
shutdown_when_empty
wait_shutdown
export EXPECTED='{ "items": [ 1, null ], "n": 4 }'
cmp_exact "$RSYSLOG_OUT_LOG"
exit_test
