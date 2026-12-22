#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check that imptcp still accepts a sender that is on the legacy
# $AllowedSender TCP list (counterpart to imptcp-allowed-sender-fail.sh).
# tcpflood connects from 127.0.0.1, which is the second entry of the list;
# the test passes if all messages arrive (seq_check).
# released under ASL 2.0
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=5 # it's just important that we get any messages at all
generate_conf
add_conf '
module(load="../plugins/imptcp/.libs/imptcp")
input(type="imptcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")

$AllowedSender TCP,128.66.0.0/16,127.0.0.1
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
:msg, contains, "msgnum:" action(type="omfile" template="outfmt"
			         file=`echo $RSYSLOG_OUT_LOG`)
'
startup
assign_tcpflood_port $RSYSLOG_DYNNAME.tcpflood_port
tcpflood -m$NUMMESSAGES
shutdown_when_empty
wait_shutdown
seq_check
exit_test
