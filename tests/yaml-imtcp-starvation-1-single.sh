#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of imtcp-starvation-1-single.sh: a single imtcp worker with
# starvationProtection.maxReads="1", both set on the input through the YAML
# frontend. With one worker the read cap must rearm the descriptor instead of
# handing it to a worker pool. Oracle: seq_check over all 10000 messages
# proves that no record was stranded by the rearm after each one-read turn.
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=10000
export QUEUE_EMPTY_CHECK_FUNC=wait_file_lines
generate_conf
add_conf '
include(file="'${RSYSLOG_DYNNAME}'.yaml")
'
cat > "${RSYSLOG_DYNNAME}.yaml" <<YAMLEOF
modules:
  - load: "../plugins/imtcp/.libs/imtcp"

inputs:
  - type: imtcp
    address: "127.0.0.1"
    port: "0"
    listenPortFileName: "${RSYSLOG_DYNNAME}.tcpflood_port"
    workerThreads: "1"
    starvationProtection.maxReads: "1"
    ruleset: main

templates:
  - name: outfmt
    type: string
    string: "%msg:F,58:2%\\n"

rulesets:
  - name: main
    filter: "*.*"
    actions:
      - type: omfile
        template: outfmt
        file: "${RSYSLOG_OUT_LOG}"
YAMLEOF
startup
# startup only autodetects the port file in the RainerScript config
assign_tcpflood_port "$RSYSLOG_DYNNAME.tcpflood_port"
tcpflood -m $NUMMESSAGES
shutdown_when_empty
wait_shutdown
seq_check
exit_test
