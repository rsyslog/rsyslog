#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Julien Thomas @ ZENETYS
# This file is part of the rsyslog project, released under ASL 2.0
# imudp writes a truncated datagram to oversizemsg.errorfile before the
# parsers run, which reads timegenerated and timereported. pmrelayed must
# still restore timegenerated, and the RFC 3164 date of the message must take
# the year and time zone of the restored time.
# Oracle: exact output after synchronized shutdown.
. "${srcdir:=.}/diag.sh" init
require_plugin imudp
require_plugin pmrelayed ../contrib/pmrelayed
generate_conf
add_conf '
global(net.enableDNS="off")
module(load="../plugins/imudp/.libs/imudp")
module(load="../contrib/pmrelayed/.libs/pmrelayed")
template(name="outfmt" type="string"
 string="%timegenerated:::date-rfc3339%|%timereported:::date-rfc3339%\n")
ruleset(name="relay" parser=["rsyslog.relayed", "rsyslog.rfc3164"]) {
 action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
input(type="imudp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.udp_port"
      ruleset="relay" maxMessageSize="200" oversizemsg.errorfile="'$RSYSLOG_DYNNAME'.oversize.log"
      oversizemsg.report="off" oversizemsg.input.mode="truncate")
'
startup
assign_file_content UDP_PORT "${RSYSLOG_DYNNAME}.udp_port"
tcpflood -Tudp -p"$UDP_PORT" -m1 \
	-M "{\"timegenerated\":\"2001-02-03T04:05:06+05:30\"}<13>Feb  5 01:02:03 host1 tag1: $(printf 'x%.0s' $(seq 300))"
wait_file_lines "$RSYSLOG_OUT_LOG" 1
shutdown_when_empty
wait_shutdown
content_check '"timegenerated"' "$RSYSLOG_DYNNAME.oversize.log"
export EXPECTED='2001-02-03T04:05:06+05:30|2001-02-05T01:02:03+05:30'
cmp_exact
exit_test
