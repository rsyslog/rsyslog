#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Julien Thomas @ ZENETYS
# This file is part of the rsyslog project, released under ASL 2.0
# imudp writes a truncated datagram to oversizemsg.errorfile before the
# parsers run, and that record holds timereported. The RFC 5424 parser then
# sets timereported from the message date, which templates must show.
# Oracle: exact output after synchronized shutdown.
. "${srcdir:=.}/diag.sh" init
require_plugin imudp
generate_conf
add_conf '
module(load="../plugins/imudp/.libs/imudp")
template(name="outfmt" type="string" string="%timereported:::date-rfc3339%\n")
ruleset(name="udp") {
 action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
input(type="imudp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.udp_port"
      ruleset="udp" maxMessageSize="200" oversizemsg.errorfile="'$RSYSLOG_DYNNAME'.oversize.log"
      oversizemsg.report="off" oversizemsg.input.mode="truncate")
'
startup
assign_file_content UDP_PORT "${RSYSLOG_DYNNAME}.udp_port"
tcpflood -Tudp -p"$UDP_PORT" -m1 \
	-M "<13>1 2001-02-03T04:05:06+05:30 host1 app1 - - - $(printf 'x%.0s' $(seq 300))"
wait_file_lines "$RSYSLOG_OUT_LOG" 1
shutdown_when_empty
wait_shutdown
content_check '"timereported"' "$RSYSLOG_DYNNAME.oversize.log"
export EXPECTED='2001-02-03T04:05:06+05:30'
cmp_exact
exit_test
