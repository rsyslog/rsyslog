#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Julien Thomas @ ZENETYS
# This file is part of the rsyslog project, released under ASL 2.0
# With repeated message reduction, the input rate limiter parses a message
# before it counts it, so pmrelayed has already applied the header. The
# limiter must still count on the receiver clock, not on the restored
# timegenerated: headers with times years apart must not start a new window
# for each message.
# Oracle: exact output after the first drop is reported and a synchronized
# shutdown. The messages are sent over one connection, so their order is kept.
. "${srcdir:=.}/diag.sh" init
require_plugin imtcp
require_plugin pmrelayed ../contrib/pmrelayed
generate_conf
add_conf '
global(processInternalMessages="on")
$RepeatedMsgReduction on
module(load="../plugins/imtcp/.libs/imtcp")
module(load="../contrib/pmrelayed/.libs/pmrelayed")
template(name="outfmt" type="string" string="%timegenerated:::date-rfc3339%|%msg%\n")
ruleset(name="relay" parser=["rsyslog.relayed", "rsyslog.rfc3164"]) {
 action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
input(type="imtcp" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port" ruleset="relay"
      ratelimit.interval="3600" ratelimit.burst="2")
'
cat > "$RSYSLOG_DYNNAME.input" <<'INPUT'
{"timegenerated":"2001-02-03T04:05:06Z"}<13>Feb  5 01:02:03 host1 tag1: first
{"timegenerated":"2003-02-03T04:05:06Z"}<13>Feb  5 01:02:03 host1 tag1: second
{"timegenerated":"2001-02-03T04:05:07Z"}<13>Feb  5 01:02:03 host1 tag1: third
{"timegenerated":"2003-02-03T04:05:07Z"}<13>Feb  5 01:02:03 host1 tag1: fourth
INPUT
startup
tcpflood -I "$RSYSLOG_DYNNAME.input"
wait_content 'begin to drop messages due to rate-limiting' "$RSYSLOG_DYNNAME.started"
shutdown_when_empty
wait_shutdown
export EXPECTED='2001-02-03T04:05:06Z| first
2003-02-03T04:05:06Z| second'
cmp_exact
exit_test
