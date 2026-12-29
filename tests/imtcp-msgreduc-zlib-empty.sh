#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Regression test: with $RepeatedMsgReduction on, ratelimitMsg() parses
# messages early. A legacy 'z' compressed frame whose zlib stream inflates
# to nothing fails that early parse (RS_RET_EMPTY_MSG) and is reported to
# the input as RS_RET_DISCARDMSG ("message consumed"). The message object
# must then be destructed by the ratelimiter; previously it was leaked, one
# smsg_t per received frame, which a remote sender could use to exhaust
# memory.
#
# Stimulus: a few hundred such frames ("z" + zlib.compress(b"")) followed
# by one normal marker message on the same imtcp session.
# Functional oracle: the marker arrives exactly once (ordering on the single
# session proves all bogus frames were processed before it) and rsyslogd
# shuts down cleanly (proper termination marker checked by wait_shutdown).
# Leak oracle: this test does not detect the leak by itself. It is caught
# by the -vg variant (valgrind --leak-check, nonzero exit fails the test)
# and by LeakSanitizer when run under an ASan build with leak detection
# enabled and rsyslogd's stderr inspected.
# added 2026-11-15, released under ASL 2.0
# yaml-imtcp-msgreduc-zlib-empty.sh runs the same with the YAML frontend.
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=1
export NUM_ZFRAMES=${NUM_ZFRAMES:-300}
generate_conf
add_conf '
$RepeatedMsgReduction on
'
if [ "${USE_YAML:-no}" = "yes" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
modules:
  - load: "../plugins/imtcp/.libs/imtcp"

inputs:
  - type: imtcp
    address: "127.0.0.1"
    port: "0"
    listenPortFileName: "$RSYSLOG_DYNNAME.tcpflood_port"
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
'
else
	add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")
'
fi
add_conf '
template(name="outfmt" type="string" string="%msg%\n")
:msg, contains, "zlib-empty-marker" action(type="omfile" template="outfmt"
			         file="'$RSYSLOG_OUT_LOG'")
'
startup
# startup finds the port file only if the main configuration names it
assign_tcpflood_port "$RSYSLOG_DYNNAME.tcpflood_port"
# 'z' + zlib stream of empty input (78 9c 03 00 00 00 00 01), LF framed
: > "$RSYSLOG_DYNNAME.input"
for i in $(seq 1 $NUM_ZFRAMES); do
	printf 'z\170\234\003\000\000\000\000\001\n'
done >> "$RSYSLOG_DYNNAME.input"
printf '<13>Nov 15 10:00:00 host tag: zlib-empty-marker\n' >> "$RSYSLOG_DYNNAME.input"
tcpflood -B -I "$RSYSLOG_DYNNAME.input"
wait_file_lines "$RSYSLOG_OUT_LOG" 1
shutdown_when_empty
wait_shutdown
content_count_check "zlib-empty-marker" 1
exit_test
