#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Julien Thomas @ ZENETYS
# This file is part of the rsyslog project, released under ASL 2.0
# imudp leaves the relay address, name and port to be filled in when first
# read. pmrelayed fills them in before it applies the header, otherwise the
# relay values would later overwrite the restored address and name, and a
# header without address would leave fromhost-ip empty.
# Oracle: exact output after synchronized shutdown. The messages are sent one
# by one to a single loopback listener, so their order is kept. The relay
# port is not known in advance and is printed as "conn".
. "${srcdir:=.}/diag.sh" init
require_plugin imudp
require_plugin pmrelayed ../contrib/pmrelayed
generate_conf
add_conf '
global(net.enableDNS="off")
module(load="../plugins/imudp/.libs/imudp")
module(load="../contrib/pmrelayed/.libs/pmrelayed")
template(name="outfmt" type="string" string="%fromhost-ip%|%fromhost%|%$.port%|%msg%\n")
ruleset(name="relay" parser=["rsyslog.relayed", "rsyslog.rfc3164"]) {
 set $.port = $fromhost-port;
 if $.port != "514" then set $.port = "conn";
 action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
input(type="imudp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.udp_port"
      ruleset="relay")
'
startup
assign_file_content UDP_PORT "${RSYSLOG_DYNNAME}.udp_port"
tcpflood -Tudp -p"$UDP_PORT" -m1 -M '{"fromhost-ip":"192.0.2.10"}<13>Feb  5 01:02:03 host1 tag1: address only'
tcpflood -Tudp -p"$UDP_PORT" -m1 \
	-M '{"fromhost-ip":"192.0.2.11","fromhost":"host11","fromhost-port":514}<13>Feb  5 01:02:03 host1 tag1: all keys'
tcpflood -Tudp -p"$UDP_PORT" -m1 -M '{"fromhost":"host12"}<13>Feb  5 01:02:03 host1 tag1: name only'
wait_file_lines "$RSYSLOG_OUT_LOG" 3
shutdown_when_empty
wait_shutdown
export EXPECTED='192.0.2.10|127.0.0.1|conn| address only
192.0.2.11|host11|514| all keys
127.0.0.1|host12|conn| name only'
cmp_exact
exit_test
