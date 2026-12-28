#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# Verifies that omudpspoof discards a message whose source template does not
# yield an IPv4 address, instead of sending it with an undefined source
# address, and that the error is reported once, not per message.
# Setup: a receiver (imudp) and a sender with two omudpspoof actions to it,
# one with the invalid source "not-an-ip", one with 127.0.0.1.
# Oracle: the receiver gets each message exactly once (seq_check fails on
# the duplicates the invalid action would add), and the sender logs the
# module error exactly once for NUMMESSAGES messages and no per-message
# "message lost" error from the action framework.
# Raw sockets need root.
# This file is part of the rsyslog project, released under ASL 2.0.
echo This test must be run as root [raw socket access required]
if [ "$EUID" -ne 0 ]; then
    exit 77
fi
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=20
export TCPFLOOD_EXTRA_OPTS="-b1 -W1"
generate_conf
add_conf '
module(load="../plugins/imudp/.libs/imudp")
input(type="imudp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.udp.port")

template(name="outfmt" type="string" string="%msg:F,58:2%\n")
:msg, contains, "msgnum:" action(type="omfile" template="outfmt" file="'$RSYSLOG_OUT_LOG'")
'
startup
assign_file_content UDP_PORT "$RSYSLOG_DYNNAME.udp.port"

generate_conf 2
add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" port="'$TCPFLOOD_PORT'")
module(load="../plugins/omudpspoof/.libs/omudpspoof")

template(name="badsrc" type="string" string="not-an-ip")
template(name="goodsrc" type="string" string="127.0.0.1")

if $msg contains "msgnum:" then {
    action(type="omudpspoof" target="127.0.0.1" port="'$UDP_PORT'" sourcetemplate="badsrc")
    action(type="omudpspoof" target="127.0.0.1" port="'$UDP_PORT'" sourcetemplate="goodsrc")
} else {
    action(type="omfile" file="'$RSYSLOG2_OUT_LOG'")
}
' 2
startup 2
tcpflood -m$NUMMESSAGES -i1
wait_file_lines "$RSYSLOG_OUT_LOG" $NUMMESSAGES
shutdown_when_empty 2
wait_shutdown 2
shutdown_when_empty
wait_shutdown
seq_check 1 $NUMMESSAGES
content_count_check "source address 'not-an-ip' is not a valid IPv4 address" 1 "$RSYSLOG2_OUT_LOG"
content_count_check "message lost, could not be processed" 0 "$RSYSLOG2_OUT_LOG"
exit_test
