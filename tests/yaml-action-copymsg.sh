#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# part of the rsyslog project, released under ASL 2.0
# YAML companion of action-copymsg.sh: action.copymsg set through the YAML
# frontend on a queued action. The ruleset changes $!val after the action,
# so the oracle is that every output line still carries the value seen at
# enqueue time ("before") and that all messages arrive (seq_check). The action
# queue collects a batch of up to 2000 messages and waits 2 seconds after the
# last one (mindequeuebatchsize) before the action renders any of them, so
# every later modification has happened by then.
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=1000
generate_conf
add_conf '
include(file="'${RSYSLOG_DYNNAME}'.yaml")
call main
'
cat > "${RSYSLOG_DYNNAME}.yaml" << 'YAMLEOF'
templates:
  - name: outfmt
    type: string
    string: "%msg:F,58:2%,%$!val%\n"

rulesets:
  - name: main
    statements:
      - if: '$msg contains "msgnum:"'
        then:
          - set:
              var: "$!val"
              expr: '"before"'
          - type: omfile
            file: "${RSYSLOG_OUT_LOG}"
            template: outfmt
            queue.type: LinkedList
            queue.size: 4000
            queue.dequeuebatchsize: 2000
            queue.mindequeuebatchsize: 2000
            queue.mindequeuebatchsize.timeout: 2000
            action.copymsg: "on"
          - set:
              var: "$!val"
              expr: '"after"'
YAMLEOF
sed -i "s|\${RSYSLOG_OUT_LOG}|${RSYSLOG_OUT_LOG}|g" "${RSYSLOG_DYNNAME}.yaml"
startup
injectmsg
shutdown_when_empty
wait_shutdown
if grep -qv ',before$' "$RSYSLOG_OUT_LOG"; then
	echo "FAIL: queued copy saw a later modification:"
	grep -v ',before$' "$RSYSLOG_OUT_LOG" | head -n 5
	error_exit 1
fi
sed -i 's/,before$//' "$RSYSLOG_OUT_LOG"
seq_check
exit_test
