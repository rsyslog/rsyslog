#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# pmaixforwardedfrom: the parser shortens
# the raw message in place in two steps ("From host:" / "Message forwarded
# from host:" -> "host") and must put the NUL terminator at the new length
# after each step. Message 1 takes both steps, message 2 only the first (no
# colon after the host, the parser gives up after removing the preamble). The old code stored LF there and the NUL one byte later, so the
# C string of the raw message was one byte longer than its counted length
# (templates read by length since cc53475d2, so %rawmsg% does not show it).
# Oracle 1: the exact %rawmsg% output (normalized header, counted length).
# Oracle 2: the debug log line "processBATCH: next msg N: <rawmsg>" prints
# the raw message as a C string (%.128s), so a stray LF shows up as an empty
# line right after it. The test fails if that line is followed by an empty
# line (old code), and passes if it is followed by the next debug entry.
. "${srcdir:=.}/diag.sh" init
require_plugin imtcp
export RSYSLOG_DEBUG="debug nostdout"
export RSYSLOG_DEBUGLOG="$RSYSLOG_DYNNAME.debug"
generate_conf
add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
module(load="../contrib/pmaixforwardedfrom/.libs/pmaixforwardedfrom")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port" ruleset="test")
template(name="outfmt" type="string" string="%rawmsg%\n")
ruleset(name="test" parser=["rsyslog.aixforwardedfrom","rsyslog.rfc3164"]) {
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}'
startup
tcpflood -m1 -M '<14>Jun 10 12:34:56 From server: app: done'
tcpflood -m1 -M '<14>Jun 10 12:34:56 From server app done'
shutdown_when_empty
wait_shutdown
export EXPECTED='<14>Jun 10 12:34:56 server app: done
<14>Jun 10 12:34:56 server app done'
cmp_exact
check_rawmsg_terminated() {
    if ! command grep -q "processBATCH: next msg [0-9]*: $1\$" "$RSYSLOG_DEBUGLOG"; then
        echo "FAIL: debug line for '$1' not found"; error_exit 1
    fi
    if command grep -A1 "processBATCH: next msg [0-9]*: $1\$" "$RSYSLOG_DEBUGLOG" | tail -n1 | command grep -qx ''; then
        echo "FAIL: raw message '$1' is followed by a stray LF before its NUL terminator"
        command grep -A1 "processBATCH: next msg [0-9]*: $1\$" "$RSYSLOG_DEBUGLOG" | cat -A
        error_exit 1
    fi
}
check_rawmsg_terminated '<14>Jun 10 12:34:56 server app: done'
check_rawmsg_terminated '<14>Jun 10 12:34:56 server app done'
exit_test
