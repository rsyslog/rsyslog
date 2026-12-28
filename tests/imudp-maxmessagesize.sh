#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# Verify the per-input maxMessageSize of imudp: it may only LOWER the global
# maxMessageSize for one input. Two inputs share a global limit of 600 bytes;
# the first input caps messages at 230 bytes, the second has no own limit.
#
# Oracle (UDP, one datagram per message): both inputs get the same message (tcpflood -d400, ~450 bytes). The input with the cap must
# deliver a first message of exactly 230 bytes (rawmsg length), the input without
# it must deliver the message uncut (longer than 300, below the global 600).
# The excess of the capped message may follow as a further message (split
# handling); only the FIRST message per input is evaluated, so the check does not
# depend on the oversize handling mode.
# Synchronization: UDP gives no delivery signal and the output action is
# unfiltered, so rsyslog's own startup messages also land in the output file
# and a line count cannot show that both datagrams were processed. Before
# shutdown the test therefore waits for one line from each input ("capped|"
# and "uncapped|" at line start, wait_content). A datagram that never
# arrives fails the test after TB_TEST_TIMEOUT; that is hang protection only.
. ${srcdir:=.}/diag.sh init
require_plugin imudp
generate_conf
add_conf '
global(maxMessageSize="600")
module(load="../plugins/imudp/.libs/imudp")
input(type="imudp" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.port1" name="capped" maxMessageSize="230" oversizemsg.errorfile="'$RSYSLOG_DYNNAME'.oversize.log" oversizemsg.report="off" oversizemsg.input.mode="truncate" address="127.0.0.1")
input(type="imudp" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.port2" name="uncapped" address="127.0.0.1")

template(name="outfmt" type="string" string="%inputname%|%rawmsg%\n")
action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
startup
assign_tcpflood_port "$RSYSLOG_DYNNAME.port1"
assign_tcpflood_port2 "$RSYSLOG_DYNNAME.port2"
tcpflood -Tudp -p$TCPFLOOD_PORT -m1 -d400
tcpflood -Tudp -p$TCPFLOOD_PORT2 -m1 -d400
# UDP input: an empty queue does not show that imudp has read everything,
# and other lines may be in the file: wait for a line from each input
wait_content '^capped|'
wait_content '^uncapped|'
shutdown_when_empty
wait_shutdown

capped=$(grep '^capped|' $RSYSLOG_OUT_LOG | head -n1 | cut -d'|' -f2- | tr -d "\n" | awk '{print length($0)}')
uncapped=$(grep '^uncapped|' $RSYSLOG_OUT_LOG | head -n1 | cut -d'|' -f2- | tr -d "\n" | awk '{print length($0)}')
if [ "$capped" != "230" ]; then
	echo "FAIL: capped input first message length $capped, expected 230"
	cat $RSYSLOG_OUT_LOG
	error_exit 1
fi
if [ "$uncapped" -le 300 ] || [ "$uncapped" -gt 600 ]; then
	echo "FAIL: uncapped input first message length $uncapped, expected 301..600"
	cat $RSYSLOG_OUT_LOG
	error_exit 1
fi
# per-input oversizemsg.errorfile: the oversize message of the capped input (and only that
# input) is written to its own error file; oversizemsg.input.mode="truncate" must not split
test -s $RSYSLOG_DYNNAME.oversize.log || { echo "FAIL: per-input oversize errorfile is empty"; error_exit 1; }
content_check '"inputname": "capped"' $RSYSLOG_DYNNAME.oversize.log
check_not_present 'uncapped' $RSYSLOG_DYNNAME.oversize.log
exit_test
