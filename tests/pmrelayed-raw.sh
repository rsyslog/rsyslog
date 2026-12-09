#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Julien Thomas @ ZENETYS
# This file is part of the rsyslog project, released under ASL 2.0
# pmrelayed removes the prefix and the JSON header from the raw message, which
# then starts right after the closing brace, even when a comment or JSON text
# follows, and passes any other message on unchanged: no header, not JSON, not
# an object, header not closed, not at the start or with nothing after it, and,
# for a parser with a prefix, a message that does not start with exactly that
# prefix followed by the header.
# Oracle: exact output after synchronized shutdown. The two inputs get their
# messages one after the other, so the output order is fixed.
. "${srcdir:=.}/diag.sh" init
require_plugin imtcp
require_plugin pmrelayed ../contrib/pmrelayed
prefix_portfile="${RSYSLOG_DYNNAME}.prefix.port"
generate_conf
add_conf '
global(net.enableDNS="off")
module(load="../plugins/imtcp/.libs/imtcp")
module(load="../contrib/pmrelayed/.libs/pmrelayed")
parser(name="relayed.prefix" type="pmrelayed" prefix="RLY1 ")
template(name="outfmt" type="string" string="%inputname%|%fromhost-ip%|%rawmsg%\n")
ruleset(name="relay" parser=["rsyslog.relayed", "rsyslog.rfc5424", "rsyslog.rfc3164"]) {
 action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
ruleset(name="relayPrefix" parser=["relayed.prefix", "rsyslog.rfc5424", "rsyslog.rfc3164"]) {
 action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
input(type="imtcp" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port"
 ruleset="relay" name="default")
input(type="imtcp" port="0" listenPortFileName="'$prefix_portfile'"
 ruleset="relayPrefix" name="prefix")
'
cat > "$RSYSLOG_DYNNAME.input" <<'INPUT'
{"fromhost-ip":"192.0.2.1"}<13>Feb  5 01:02:03 h tag: header removed
{} <13>Feb  5 01:02:03 h tag: space after the header kept
{"a":{"b":"}"}}<13>Feb  5 01:02:03 h tag: nested object
{"fromhost-ip":"192.0.2.8"}/* } */<13>Feb  5 01:02:03 h tag: comment after the header kept
{"fromhost-ip":"192.0.2.9" /* } */}<13>Feb  5 01:02:03 h tag: comment in the header
{"fromhost-ip":"192.0.2.10"}{"msg":"JSON message"}
{"a":"} <13>Feb  5 01:02:03 h tag: header not closed
<13>Feb  5 01:02:03 h tag: no header
{oops <13>Feb  5 01:02:03 h tag: not JSON
["192.0.2.2"]<13>Feb  5 01:02:03 h tag: not an object
 {"fromhost-ip":"192.0.2.3"}<13>Feb  5 01:02:03 h tag: header not at the start
{"fromhost-ip":"192.0.2.4"}
INPUT
cat > "$RSYSLOG_DYNNAME.prefix.input" <<'INPUT'
RLY1 {"fromhost-ip":"192.0.2.5"}<13>Feb  5 01:02:03 h tag: prefix and header removed
RLY1 {}<13>Feb  5 01:02:03 h tag: prefix and empty header removed
RLY1 {"fromhost-ip":"192.0.2.11"}/* } */<13>Feb  5 01:02:03 h tag: comment after the prefixed header kept
{"fromhost-ip":"192.0.2.6"}<13>Feb  5 01:02:03 h tag: no prefix
RLY1{"fromhost-ip":"192.0.2.7"}<13>Feb  5 01:02:03 h tag: incomplete prefix
RLY1 <13>Feb  5 01:02:03 h tag: prefix without header
RLY
INPUT
startup
wait_file_exists "$prefix_portfile"
tcpflood -I "$RSYSLOG_DYNNAME.input"
wait_file_lines "$RSYSLOG_OUT_LOG" 12
tcpflood -p "$(cat "$prefix_portfile")" -I "$RSYSLOG_DYNNAME.prefix.input"
wait_file_lines "$RSYSLOG_OUT_LOG" 19
shutdown_when_empty
wait_shutdown
export EXPECTED='default|192.0.2.1|<13>Feb  5 01:02:03 h tag: header removed
default|127.0.0.1| <13>Feb  5 01:02:03 h tag: space after the header kept
default|127.0.0.1|<13>Feb  5 01:02:03 h tag: nested object
default|192.0.2.8|/* } */<13>Feb  5 01:02:03 h tag: comment after the header kept
default|192.0.2.9|<13>Feb  5 01:02:03 h tag: comment in the header
default|192.0.2.10|{"msg":"JSON message"}
default|127.0.0.1|{"a":"} <13>Feb  5 01:02:03 h tag: header not closed
default|127.0.0.1|<13>Feb  5 01:02:03 h tag: no header
default|127.0.0.1|{oops <13>Feb  5 01:02:03 h tag: not JSON
default|127.0.0.1|["192.0.2.2"]<13>Feb  5 01:02:03 h tag: not an object
default|127.0.0.1| {"fromhost-ip":"192.0.2.3"}<13>Feb  5 01:02:03 h tag: header not at the start
default|127.0.0.1|{"fromhost-ip":"192.0.2.4"}
prefix|192.0.2.5|<13>Feb  5 01:02:03 h tag: prefix and header removed
prefix|127.0.0.1|<13>Feb  5 01:02:03 h tag: prefix and empty header removed
prefix|192.0.2.11|/* } */<13>Feb  5 01:02:03 h tag: comment after the prefixed header kept
prefix|127.0.0.1|{"fromhost-ip":"192.0.2.6"}<13>Feb  5 01:02:03 h tag: no prefix
prefix|127.0.0.1|RLY1{"fromhost-ip":"192.0.2.7"}<13>Feb  5 01:02:03 h tag: incomplete prefix
prefix|127.0.0.1|RLY1 <13>Feb  5 01:02:03 h tag: prefix without header
prefix|127.0.0.1|RLY'
cmp_exact
exit_test
