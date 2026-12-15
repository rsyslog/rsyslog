#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Verify that a legacy "$AllowedSender UDP" list with only a hostname
# wildcard rejects a sender whose name does not match. imudp resolves the
# sender and denies it like an IP-denied sender, so the message must never
# reach an action. Regression test: the decision used to be deferred to the
# main queue, which marked the message discarded but still executed it.
#
# Stimulus: one message to the restricted listener, then a marker to a second
# listener whose listener-level allowedSender permits 127.0.0.1.
# Oracle: both listeners are served by the single imudp worker in socket
# readiness order, so the denied message is handled no later than the marker.
# We wait for the marker, shut down after the main queue is empty, and then
# require that the restricted listener's ruleset did not create its output
# file and that imudp emitted its "disallowed sender" warning.
# This file is part of the rsyslog project, released under ASL 2.0
. ${srcdir:=.}/diag.sh init
require_plugin imudp

DENY_LOG="${RSYSLOG_DYNNAME}.deny.must-not-exist"
MARKER_LOG="${RSYSLOG_DYNNAME}.marker.log"

generate_conf
add_conf '
module(load="../plugins/imudp/.libs/imudp")
$AllowedSender UDP, *.nomatch.invalid

input(type="imudp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.deny_port"
      ruleset="deny")
input(type="imudp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.marker_port"
      allowedSender=["127.0.0.1"] ruleset="marker")

template(name="outfmt" type="string" string="%rawmsg%\n")
ruleset(name="deny") {
	action(type="omfile" template="outfmt" file="'$DENY_LOG'")
}
ruleset(name="marker") {
	action(type="omfile" template="outfmt" file="'$MARKER_LOG'")
}

action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
startup
assign_file_content DENY_PORT "${RSYSLOG_DYNNAME}.deny_port"
assign_file_content MARKER_PORT "${RSYSLOG_DYNNAME}.marker_port"

tcpflood -Tudp -p"$DENY_PORT" -m1 -M "msgnum:legacy-denied"
tcpflood -Tudp -p"$MARKER_PORT" -m1 -M "msgnum:marker"
wait_content "msgnum:marker" "$MARKER_LOG"
shutdown_when_empty
wait_shutdown

check_file_not_exists "$DENY_LOG"
content_check "imudp: UDP message from disallowed sender discarded"
exit_test
