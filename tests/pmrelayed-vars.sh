#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Julien Thomas @ ZENETYS
# This file is part of the rsyslog project, released under ASL 2.0
# pmrelayed sets $! and $. variables from the header keys starting with "!"
# or ".", and the variables survive a call to another ruleset. Values are
# stored as they are, null included, and replace previous values, "!" and
# "." alone merge an object into the whole tree, a variable that cannot be
# set is skipped, and other keys, global "/" variables included, are ignored.
# A message without header gets no variable.
# Oracle: exact output after synchronized shutdown.
. "${srcdir:=.}/diag.sh" init
require_plugin imtcp
require_plugin pmrelayed ../contrib/pmrelayed
generate_conf
add_conf '
global(net.enableDNS="off")
module(load="../plugins/imtcp/.libs/imtcp")
module(load="../contrib/pmrelayed/.libs/pmrelayed")
template(name="outfmt" type="string" string="%fromhost-ip%|%$!%|%$.%|%$/g%|%msg%\n")
ruleset(name="out") {
 action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
ruleset(name="relay" parser=["rsyslog.relayed", "rsyslog.rfc5424", "rsyslog.rfc3164"]) {
 call out
}
input(type="imtcp" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port" ruleset="relay")
'
cat > "$RSYSLOG_DYNNAME.input" <<'INPUT'
{"fromhost-ip":"192.0.2.1","!site":"paris",".hop":1,"!a!b":[1,2]}<13>Feb  5 01:02:03 h tag: variables
{"!":{"x":1},".":{"y":true},"!z":null,".n":null}<13>Feb  5 01:02:03 h tag: whole trees and null
{"!o":{"k":1},"!o!k!z":1,"!o!n":3,"!":"leaf"}<13>Feb  5 01:02:03 h tag: variables skipped
{"!r":{"k":{"x":1},"m":{"y":1}},"!r!k":"v","!r!m":{"z":2}}<13>Feb  5 01:02:03 h tag: variables replaced
{"/g":1,"$!x":1,"x":1}<13>Feb  5 01:02:03 h tag: keys ignored
<13>Feb  5 01:02:03 h tag: no header
INPUT
startup
tcpflood -I "$RSYSLOG_DYNNAME.input"
wait_file_lines "$RSYSLOG_OUT_LOG" 6
shutdown_when_empty
wait_shutdown
export EXPECTED='192.0.2.1|{ "site": "paris", "a": { "b": [ 1, 2 ] } }|{ "hop": 1 }|| variables
127.0.0.1|{ "x": 1, "z": null }|{ "y": true, "n": null }|| whole trees and null
127.0.0.1|{ "o": { "k": 1, "n": 3 } }||| variables skipped
127.0.0.1|{ "r": { "k": "v", "m": { "z": 2 } } }||| variables replaced
127.0.0.1|||| keys ignored
127.0.0.1|||| no header'
cmp_exact
exit_test
