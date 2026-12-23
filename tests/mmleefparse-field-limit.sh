#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A replacement at the field limit must succeed. Adding a distinct name
# beyond the limit must leave no partial fields and fail parsing.
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=2 QUEUE_EMPTY_CHECK_FUNC=wait_file_lines
generate_conf
add_conf '
module(load="../plugins/mmleefparse/.libs/mmleefparse")
module(load="../plugins/imptcp/.libs/imptcp")
input(type="imptcp" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")
template(name="outfmt" type="string" string="%parsesuccess%|%$!leef!fields!key256%\n")
if $syslogtag == "LEEF:" then {
    action(type="mmleefparse" container="!leef" delimiter="|")
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
startup
fields=$(printf 'key%s=v|' {1..256})
for last in key256 key257; do
    tcpflood -m1 -M "\"<14>Sep 17 13:45:35 host LEEF:1.0|vendor|product|1|event|${fields}${last}=last\""
done
shutdown_when_empty
wait_shutdown
grep -Fxq 'OK|last' "$RSYSLOG_OUT_LOG" || error_exit 1
grep -Fxq 'FAIL|' "$RSYSLOG_OUT_LOG" || error_exit 1
exit_test
