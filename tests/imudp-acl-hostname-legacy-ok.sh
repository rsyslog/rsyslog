#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Verify that a legacy "$AllowedSender UDP" hostname wildcard that matches
# the sender permits its messages. imudp resolves the sender and takes the
# decision itself; the regular fromhost resolution must still work
# afterwards, including fromhost-port (the former deferred main queue check
# replaced fromhost and thereby lost fromhost-port).
#
# The portable "?*" wildcard matches every non-empty name returned by
# rsyslog's resolver. This deliberately avoids deriving a pattern with
# getent: on some systems (notably Solaris), gethostbyaddr() and
# getnameinfo() can select different canonical aliases for the same address.
# Stimulus: NUMMESSAGES messages from 127.0.0.1 to the restricted listener.
# Oracle: all messages must arrive (wait_file_lines), each with a non-empty
# fromhost-port.
# This file is part of the rsyslog project, released under ASL 2.0
. ${srcdir:=.}/diag.sh init
require_plugin imudp

LOOPBACK_PATTERN='?*'

export NUMMESSAGES=3
generate_conf
add_conf '
module(load="../plugins/imudp/.libs/imudp")
$AllowedSender UDP, '$LOOPBACK_PATTERN'

input(type="imudp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.udp_port"
      ruleset="allow")

template(name="outfmt" type="string" string="port=%fromhost-port%|%rawmsg%\n")
ruleset(name="allow") {
	action(type="omfile" template="outfmt" file="'$RSYSLOG_OUT_LOG'")
}
'
startup
assign_file_content UDP_PORT "${RSYSLOG_DYNNAME}.udp_port"

tcpflood -Tudp -p"$UDP_PORT" -m"$NUMMESSAGES" -M "msgnum:legacy-allowed"
wait_file_lines "$RSYSLOG_OUT_LOG" "$NUMMESSAGES" 100
shutdown_when_empty
wait_shutdown

content_check_with_count "msgnum:legacy-allowed" "$NUMMESSAGES"
count=$(grep -c -E '^port=[0-9]+\|' "$RSYSLOG_OUT_LOG")
if [ "$count" != "$NUMMESSAGES" ]; then
	echo "FAIL: expected $NUMMESSAGES lines with fromhost-port, found $count"
	cat -n "$RSYSLOG_OUT_LOG"
	error_exit 1
fi
exit_test
