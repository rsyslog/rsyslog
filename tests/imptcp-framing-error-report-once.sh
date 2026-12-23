#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check that imptcp reports octet-count framing errors only for the first
# malformed frame of a session.
# One session sends 50 lines "0x" (no SP after the count, count is 0), a second
# one 50 lines "999999 " (count above maxFrameSize). The test passes if each
# of the four resulting error messages is logged exactly once and if the
# regular message that follows on each session is still received.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
global(processInternalMessages="on")
module(load="../plugins/imptcp/.libs/imptcp")
input(type="imptcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")

action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
startup
for i in $(seq 50); do printf '0x\n'; done > $RSYSLOG_DYNNAME.bad-delimiter
printf '<14>host tag: after-bad-delimiter\n' >> $RSYSLOG_DYNNAME.bad-delimiter
for i in $(seq 50); do printf '999999 \n'; done > $RSYSLOG_DYNNAME.too-large
printf '<14>host tag: after-too-large\n' >> $RSYSLOG_DYNNAME.too-large
tcpflood -I $RSYSLOG_DYNNAME.bad-delimiter
tcpflood -I $RSYSLOG_DYNNAME.too-large
shutdown_when_empty
wait_shutdown

content_count_check "delimiter is not SP" 1
content_count_check "invalid octet count" 1
content_count_check "received oversize message from peer" 1
content_count_check "frame too large" 1
content_check "after-bad-delimiter"
content_check "after-too-large"
exit_test
