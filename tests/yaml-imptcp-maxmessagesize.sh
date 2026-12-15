#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# YAML companion of imptcp-maxmessagesize.sh. Verify the per-input maxMessageSize of imptcp: it may only LOWER the global
# maxMessageSize for one input. Two inputs share a global limit of 600 bytes;
# the first input caps messages at 230 bytes, the second has no own limit.
#
# Oracle: both inputs get the same message (tcpflood -d400, ~450 bytes on the wire). The input with the cap must
# deliver a first message of exactly 230 bytes (rawmsg length), the input without
# it must deliver the message uncut (longer than 300, below the global 600).
# The excess of the capped message may follow as a further message (split
# handling); only the FIRST message per input is evaluated, so the check does not
# depend on the oversize handling mode.
. ${srcdir:=.}/diag.sh init
require_plugin imptcp
generate_conf
add_conf '
include(file="'${RSYSLOG_DYNNAME}'.yaml")
'

cat > "${RSYSLOG_DYNNAME}.yaml" <<YAMLEOF
global:
  maxMessageSize: "600"

modules:
  - load: "../plugins/imptcp/.libs/imptcp"

inputs:
  - type: imptcp
    name: capped
    port: "0"
    listenPortFileName: "${RSYSLOG_DYNNAME}.port1"
    maxMessageSize: "230"
    oversizemsg.errorfile: "${RSYSLOG_DYNNAME}.oversize.log"
    oversizemsg.report: "off"
    oversizemsg.input.mode: "truncate"
    address: "127.0.0.1"
    ruleset: main
  - type: imptcp
    name: uncapped
    port: "0"
    listenPortFileName: "${RSYSLOG_DYNNAME}.port2"
    address: "127.0.0.1"
    ruleset: main

templates:
  - name: outfmt
    type: string
    string: "%inputname%|%rawmsg%\\n"

rulesets:
  - name: main
    script: |
      action(type="omfile" file="${RSYSLOG_OUT_LOG}" template="outfmt")
YAMLEOF

startup
assign_tcpflood_port "$RSYSLOG_DYNNAME.port1"
assign_tcpflood_port2 "$RSYSLOG_DYNNAME.port2"
tcpflood -p$TCPFLOOD_PORT -m1 -d400
tcpflood -p$TCPFLOOD_PORT2 -m1 -d400
shutdown_when_empty
wait_shutdown

capped=$(grep '^capped|' $RSYSLOG_OUT_LOG | head -n1 | cut -d'|' -f2- | tr -d "\n" | awk '{print length($0)}')
uncapped=$(grep '^uncapped|' $RSYSLOG_OUT_LOG | head -n1 | cut -d'|' -f2- | tr -d "\n" | awk '{print length($0)}')
if [ "$capped" != "230" ]; then
	echo "FAIL: capped input first message length $capped, expected 230"
	cat $RSYSLOG_OUT_LOG
	error_exit 1
fi
if [ "$uncapped" -le 300 ] || [ "$uncapped" -gt 600 ]; then
	echo "FAIL: uncapped input first message length $uncapped, expected 301..600"
	cat $RSYSLOG_OUT_LOG
	error_exit 1
fi
# per-input oversizemsg.errorfile: the oversize message of the capped input (and only that
# input) is written to its own error file; oversizemsg.input.mode="truncate" must not split
test -s $RSYSLOG_DYNNAME.oversize.log || { echo "FAIL: per-input oversize errorfile is empty"; error_exit 1; }
content_check '"inputname": "capped"' $RSYSLOG_DYNNAME.oversize.log
check_not_present 'uncapped' $RSYSLOG_DYNNAME.oversize.log
ncapped=$(grep -c '^capped|' $RSYSLOG_OUT_LOG)
if [ "$ncapped" != "1" ]; then
	echo "FAIL: truncate mode must deliver exactly one capped message, got $ncapped"
	cat $RSYSLOG_OUT_LOG
	error_exit 1
fi
exit_test
