#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check that imptcp honors the legacy $AllowedSender TCP list: a connection
# from a sender that is not on the list must be refused, as imtcp does.
# tcpflood connects from 127.0.0.1 while only 128.66.0.0/16 is permitted.
# The test waits for the refusal diagnostic (so the connection is known to be
# handled before shutdown) and passes if the file written by the listener's
# ruleset was never created, i.e. no message of that sender was processed.
# Without the check in imptcp the diagnostic never shows up and the test fails.
# released under ASL 2.0
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=5 # it's just important that we get no messages at all
generate_conf
add_conf '
module(load="../plugins/imptcp/.libs/imptcp")
input(type="imptcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port" ruleset="rs")

$AllowedSender TCP,128.66.0.0/16 # this IP range is reserved by RFC5737
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
ruleset(name="rs") {
	action(type="omfile" template="outfmt" file="'$RSYSLOG_DYNNAME.must-not-be-created'")
}

action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
startup
assign_tcpflood_port $RSYSLOG_DYNNAME.tcpflood_port
tcpflood --check-only -m$NUMMESSAGES
wait_content "imptcp: connection request from disallowed sender .* discarded"
shutdown_when_empty
wait_shutdown
check_file_not_exists "$RSYSLOG_DYNNAME.must-not-be-created"
exit_test
